-- ECO-WATT 2.0 Persistent Telemetry Database Schema (MySQL)

CREATE DATABASE IF NOT EXISTS eco_watt_db;
USE eco_watt_db;

CREATE TABLE IF NOT EXISTS occupancy_history (
    id              INT AUTO_INCREMENT PRIMARY KEY,
    recorded_at     TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    operating_mode  VARCHAR(16) NOT NULL,
    room_occupied   TINYINT(1)  NOT NULL,
    load_on         TINYINT(1)  NOT NULL,
    pir_detected    TINYINT(1)  NOT NULL,
    distance_cm     INT         NOT NULL,
    threshold_cm    INT         NOT NULL,
    timeout_sec     INT         NOT NULL
);

-- Quick verification query
SELECT * FROM occupancy_history ORDER BY id DESC LIMIT 20;
