package com.ecowatt;

import com.sun.net.httpserver.Headers;
import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.sql.Connection;
import java.sql.DriverManager;
import java.sql.PreparedStatement;
import java.sql.ResultSet;
import java.sql.SQLException;
import java.sql.Statement;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * ECO-WATT 2.0 — Pure Java + MySQL (JDBC) Persistence Server
 *
 * Zero external frameworks required.
 * Only dependency needed in Eclipse Build Path: mysql-connector-j-x.x.x.jar
 *
 * Endpoints (http://localhost:8080):
 *   GET  /api/health   -> Checks server & MySQL connectivity
 *   POST /api/log      -> Persists observed dashboard telemetry into MySQL
 *   GET  /api/history  -> Returns latest 50 persisted records as JSON
 */
public class EcoWattMySQLServer {

    // ===================== MYSQL CONFIGURATION =====================
    // Update DB_USER and DB_PASS to match your local MySQL Workbench credentials
    private static final String DB_HOST = "localhost";
    private static final String DB_PORT = "3306";
    private static final String DB_NAME = "eco_watt_db";
    private static final String DB_USER = "root";
    private static final String DB_PASS = "root"; // <-- Change to your MySQL password

    private static final int SERVER_PORT = 8080;

    private static final String BASE_URL =
            "jdbc:mysql://" + DB_HOST + ":" + DB_PORT + "/?useSSL=false&allowPublicKeyRetrieval=true&serverTimezone=UTC";
    private static final String DB_URL =
            "jdbc:mysql://" + DB_HOST + ":" + DB_PORT + "/" + DB_NAME + "?useSSL=false&allowPublicKeyRetrieval=true&serverTimezone=UTC";

    public static void main(String[] args) throws Exception {
        System.out.println("=== ECO-WATT 2.0 Pure Java + MySQL Server ===");

        // 1. Load MySQL JDBC Driver & initialize database/table
        Class.forName("com.mysql.cj.jdbc.Driver");
        initDatabase();
        System.out.println("[OK] Connected to MySQL and verified table: " + DB_NAME + ".occupancy_history");

        // 2. Start built-in Java HTTP server
        HttpServer server = HttpServer.create(new InetSocketAddress(SERVER_PORT), 0);
        server.createContext("/api/health", EcoWattMySQLServer::handleHealth);
        server.createContext("/api/log", EcoWattMySQLServer::handleLog);
        server.createContext("/api/history", EcoWattMySQLServer::handleHistory);
        server.setExecutor(null);
        server.start();

        System.out.println("[OK] Listening on http://localhost:" + SERVER_PORT);
        System.out.println("     POST /api/log     -> Save dashboard telemetry to MySQL");
        System.out.println("     GET  /api/history -> Read persistent history from MySQL");
    }

    private static void initDatabase() throws SQLException {
        try (Connection conn = DriverManager.getConnection(BASE_URL, DB_USER, DB_PASS);
             Statement stmt = conn.createStatement()) {
            stmt.executeUpdate("CREATE DATABASE IF NOT EXISTS " + DB_NAME);
        }

        String createTableSql =
                "CREATE TABLE IF NOT EXISTS occupancy_history ("
                + "id INT AUTO_INCREMENT PRIMARY KEY, "
                + "recorded_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
                + "operating_mode VARCHAR(16) NOT NULL, "
                + "room_occupied TINYINT(1) NOT NULL, "
                + "load_on TINYINT(1) NOT NULL, "
                + "pir_detected TINYINT(1) NOT NULL, "
                + "distance_cm INT NOT NULL, "
                + "threshold_cm INT NOT NULL, "
                + "timeout_sec INT NOT NULL"
                + ")";

        try (Connection conn = DriverManager.getConnection(DB_URL, DB_USER, DB_PASS);
             Statement stmt = conn.createStatement()) {
            stmt.executeUpdate(createTableSql);
        }
    }

    // ===================== HTTP HANDLERS =====================

    private static void handleHealth(HttpExchange exchange) throws IOException {
        addCorsHeaders(exchange);
        if ("OPTIONS".equalsIgnoreCase(exchange.getRequestMethod())) {
            exchange.sendResponseHeaders(204, -1);
            return;
        }
        try (Connection conn = DriverManager.getConnection(DB_URL, DB_USER, DB_PASS)) {
            sendJson(exchange, 200, "{\"status\":\"ok\",\"db\":\"connected\"}");
        } catch (SQLException e) {
            sendJson(exchange, 500, "{\"status\":\"error\",\"message\":\"" + escapeJson(e.getMessage()) + "\"}");
        }
    }

    private static void handleLog(HttpExchange exchange) throws IOException {
        addCorsHeaders(exchange);
        if ("OPTIONS".equalsIgnoreCase(exchange.getRequestMethod())) {
            exchange.sendResponseHeaders(204, -1);
            return;
        }
        if (!"POST".equalsIgnoreCase(exchange.getRequestMethod())) {
            sendJson(exchange, 405, "{\"error\":\"Use POST\"}");
            return;
        }

        String body = readBody(exchange);
        String mode = extractString(body, "mode", "AUTO");
        int occupied = extractInt(body, "occupied", 0);
        int load = extractInt(body, "load", 0);
        int pir = extractInt(body, "pir", 0);
        int dist = extractInt(body, "dist", 999);
        int thresh = extractInt(body, "thresh", 80);
        int timeout = extractInt(body, "timeout", 3);

        String insertSql =
                "INSERT INTO occupancy_history "
                + "(operating_mode, room_occupied, load_on, pir_detected, distance_cm, threshold_cm, timeout_sec) "
                + "VALUES (?, ?, ?, ?, ?, ?, ?)";

        try (Connection conn = DriverManager.getConnection(DB_URL, DB_USER, DB_PASS);
             PreparedStatement ps = conn.prepareStatement(insertSql)) {
            ps.setString(1, mode);
            ps.setInt(2, occupied);
            ps.setInt(3, load);
            ps.setInt(4, pir);
            ps.setInt(5, dist);
            ps.setInt(6, thresh);
            ps.setInt(7, timeout);
            ps.executeUpdate();

            System.out.printf("[DB SAVED] mode=%s occupied=%d load=%d pir=%d dist=%dcm%n",
                    mode, occupied, load, pir, dist);
            sendJson(exchange, 201, "{\"saved\":true}");
        } catch (SQLException e) {
            System.err.println("[DB ERROR] " + e.getMessage());
            sendJson(exchange, 500, "{\"saved\":false,\"error\":\"" + escapeJson(e.getMessage()) + "\"}");
        }
    }

    private static void handleHistory(HttpExchange exchange) throws IOException {
        addCorsHeaders(exchange);
        if ("OPTIONS".equalsIgnoreCase(exchange.getRequestMethod())) {
            exchange.sendResponseHeaders(204, -1);
            return;
        }

        String selectSql =
                "SELECT id, recorded_at, operating_mode, room_occupied, load_on, "
                + "pir_detected, distance_cm, threshold_cm, timeout_sec "
                + "FROM occupancy_history ORDER BY id DESC LIMIT 50";

        StringBuilder json = new StringBuilder("[");
        try (Connection conn = DriverManager.getConnection(DB_URL, DB_USER, DB_PASS);
             PreparedStatement ps = conn.prepareStatement(selectSql);
             ResultSet rs = ps.executeQuery()) {

            boolean first = true;
            while (rs.next()) {
                if (!first) json.append(",");
                first = false;
                json.append("{")
                    .append("\"id\":").append(rs.getInt("id")).append(",")
                    .append("\"time\":\"").append(escapeJson(rs.getString("recorded_at"))).append("\",")
                    .append("\"mode\":\"").append(escapeJson(rs.getString("operating_mode"))).append("\",")
                    .append("\"occupied\":").append(rs.getInt("room_occupied")).append(",")
                    .append("\"load\":").append(rs.getInt("load_on")).append(",")
                    .append("\"pir\":").append(rs.getInt("pir_detected")).append(",")
                    .append("\"dist\":").append(rs.getInt("distance_cm")).append(",")
                    .append("\"thresh\":").append(rs.getInt("threshold_cm")).append(",")
                    .append("\"timeout\":").append(rs.getInt("timeout_sec"))
                    .append("}");
            }
            json.append("]");
            sendJson(exchange, 200, json.toString());
        } catch (SQLException e) {
            sendJson(exchange, 500, "{\"error\":\"" + escapeJson(e.getMessage()) + "\"}");
        }
    }

    // ===================== UTILITIES =====================

    private static void addCorsHeaders(HttpExchange exchange) {
        Headers h = exchange.getResponseHeaders();
        h.set("Access-Control-Allow-Origin", "*");
        h.set("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        h.set("Access-Control-Allow-Headers", "Content-Type");
        h.set("Access-Control-Allow-Private-Network", "true");
    }

    private static String readBody(HttpExchange exchange) throws IOException {
        StringBuilder sb = new StringBuilder();
        try (BufferedReader br = new BufferedReader(
                new InputStreamReader(exchange.getRequestBody(), StandardCharsets.UTF_8))) {
            String line;
            while ((line = br.readLine()) != null) {
                sb.append(line);
            }
        }
        return sb.toString();
    }

    private static void sendJson(HttpExchange exchange, int status, String json) throws IOException {
        byte[] bytes = json.getBytes(StandardCharsets.UTF_8);
        exchange.getResponseHeaders().set("Content-Type", "application/json; charset=UTF-8");
        exchange.sendResponseHeaders(status, bytes.length);
        try (OutputStream os = exchange.getResponseBody()) {
            os.write(bytes);
        }
    }

    private static String extractString(String json, String key, String defVal) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*\"([^\"]+)\"").matcher(json);
        return m.find() ? m.group(1) : defVal;
    }

    private static int extractInt(String json, String key, int defVal) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*(-?\\d+)").matcher(json);
        return m.find() ? Integer.parseInt(m.group(1)) : defVal;
    }

    private static String escapeJson(String s) {
        if (s == null) return "";
        return s.replace("\\", "\\\\").replace("\"", "\\\"");
    }
}
