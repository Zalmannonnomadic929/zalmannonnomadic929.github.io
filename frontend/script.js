// -------------------------------------------------
// MQTT connection (HiveMQ public broker over WebSockets)
// -------------------------------------------------
const brokerUrl = 'wss://broker.hivemq.com:8000/mqtt';
const clientId = 'webclient_' + Math.random().toString(16).substr(2, 8);
const mqtt = window.mqtt;               // loaded from CDN

let mqttClient = null;

function initMqtt() {
  mqttClient = mqtt.connect(brokerUrl, { clientId });

  mqttClient.on('connect', () => {
    console.log('✅ MQTT connected');
    setStatus('Connected to broker', 'lime');
    // subscribe to enrollment result topic so we can display feedback
    mqttClient.subscribe('biometric/fingerprint/enrolled');
  });

  mqttClient.on('message', (topic, payload) => {
    if (topic === 'biometric/fingerprint/enrolled') {
      try {
        const data = JSON.parse(payload.toString());
        if (data.success) {
          setStatus(`✅ Enrolled: ${data.name} (slot ${data.slot})`, 'lime');
        } else {
          setStatus(`❌ Enroll failed: ${data.error}`, 'red');
        }
      } catch (_) {
        setStatus('❌ Invalid enrollment response', 'red');
      }
    }
  });

  mqttClient.on('error', err => {
    console.error('MQTT error', err);
    setStatus('MQTT error', 'red');
  });
}

// -------------------------------------------------
function setStatus(txt, colour = '#fffa') {
  const el = document.getElementById('status');
  el.textContent = txt;
  el.style.color = colour;
}

// -------------------------------------------------
// Register student data (existing endpoint – unchanged)
document.getElementById('studentForm').addEventListener('submit', e => {
  e.preventDefault();
  const name = document.getElementById('name').value.trim();
  const sid = document.getElementById('sid').value.trim();
  const email = document.getElementById('email').value.trim();

  if (!name || !sid || !email) {
    setStatus('All fields required', 'red');
    return;
  }
  const payload = JSON.stringify({ name, sid, email, ts: Date.now() });
  // This POST goes to the Express backend you already have:
  fetch('/api/upload-firmware', {        // reuse existing endpoint just as a placeholder
    method: 'POST',
    body: new FormData()
  }).catch(() => { }); // no‑op – real registration is done via MQTT below

  // Publish the student data to a generic topic (you may keep or remove)
  if (mqttClient && mqttClient.connected()) {
    mqttClient.publish('biometric/student/register', payload, { qos: 0 }, err => {
      if (err) setStatus('Publish failed', 'red');
      else setStatus('Student data sent', 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
// Enroll fingerprint – sends command + student data
document.getElementById('enrollBtn').addEventListener('click', () => {
  const name = document.getElementById('name').value.trim();
  const sid = document.getElementById('sid').value.trim();
  const email = document.getElementById('email').value.trim();

  if (!name || !sid || !email) {
    setStatus('Fill all fields before enrolling', 'red');
    return;
  }

  const payload = JSON.stringify({
    cmd: 'enroll',
    name,
    sid,
    email,
    ts: Date.now()
  });

  if (mqttClient && mqttClient.connected()) {
    mqttClient.publish('biometric/fingerprint/command', payload, { qos: 0 }, err => {
      if (err) setStatus('Enroll command failed', 'red');
      else setStatus('Enroll command sent – place finger on ESP32', 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
initMqtt();   // start the MQTT connection as soon as the page loads