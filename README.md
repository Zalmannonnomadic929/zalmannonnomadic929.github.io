# Biometric System

A web-based biometric authentication and identity verification system hosted via GitHub Pages.

## Live Demo

Visit the live site at: `https://suhasgowdam99-dot.github.io/biometric-system.github.io/frontend/`

## Overview

<!-- Describe what your biometric system does (e.g., fingerprint/face/voice capture, enrollment, matching, or attendance/access demo). -->
This project is an IoT biometric attendance system built with an ESP32, a 300-slot fingerprint sensor, an SSD1306 OLED display, Supabase cloud storage, and a standalone web dashboard. When you click Enroll, Verify, or Delete in index.html, commands are sent over MQTT (broker.hivemq.com) to sketch_nov26b.ino, which scans or manages fingerprint templates on the hardware sensor. After each sensor action, the web app syncs the student's slot, name, sid, and email with the student_fingerprints table in Supabase and sends matched student details back to display on the ESP32's OLED screen. The interface also includes a separate Supabase Records section for viewing enrollment stats and managing stored entries without cluttering the main controls. Finally, an integrated Bio Vault AI chatbot queries your live Supabase database so you can ask questions about enrolled students, slots, IDs, and today's verified attendance directly from the browser with no local server required.

## Features

- **Enrollment Flow:** Capture and register user biometric samples.
- **Verification / Matching:** Compare live or test inputs against enrolled records.
- **Status & Feedback UI:** Clear visual cues for capture quality, match results, and errors.
- **GitHub Pages Ready:** Static hosting configuration for quick deployment and sharing.

## Tech Stack

- **Frontend:** HTML5, CSS3, JavaScript <!-- Update if using React, TypeScript, Tailwind, etc. -->
- **Biometric / ML / Hardware:** <!-- e.g., WebAuthn, face-api.js, OpenCV, WebUSB, custom API -->
- **Hosting:** GitHub Pages

## Project Structure

```text
biometric-system.github.io/
├── index.html          # Main entry point
├── css/                # Stylesheets
├── js/                 # Application & biometric logic
├── assets/             # Icons, sample data, or media
└── README.md           # Project documentation
