const express = require('express');
const cors = require('cors');
const multer = require('multer');
const path = require('path');

const app = express();
const PORT = process.env.PORT || 5000;

app.use(cors());
app.use(express.json());

// Serve static frontend build (when built)
app.use(express.static(path.join(__dirname, '..', 'frontend')));

// OTA firmware upload handling
const storage = multer.diskStorage({
  destination: function (req, file, cb) {
    cb(null, path.join(__dirname, 'uploads'));
  },
  filename: function (req, file, cb) {
    // keep original name or force .bin
    const ext = path.extname(file.originalname);
    const name = 'firmware' + (ext || '.bin');
    cb(null, name);
  }
});
const upload = multer({ storage });

app.post('/api/upload-firmware', upload.single('firmware'), (req, res) => {
  if (!req.file) {
    return res.status(400).json({ message: 'No firmware file provided' });
  }
  // In a real setup you might verify checksum, version, etc.
  console.log('Received firmware:', req.file.path);
  res.json({ message: 'Firmware uploaded successfully', filename: req.file.filename });
});

// Simple endpoint to list latest firmware
app.get('/api/latest-firmware', (req, res) => {
  const firmwarePath = path.join(__dirname, 'uploads', 'firmware.bin');
  res.sendFile(firmwarePath, err => {
    if (err) res.status(404).json({ message: 'No firmware found' });
  });
});

// Fallback for SPA routing
app.get('*', (req, res) => {
  res.sendFile(path.join(__dirname, '..', 'frontend', 'dist', 'index.html'));
});

app.listen(PORT, () => {
  console.log(`Server listening on port ${PORT}`);
});
