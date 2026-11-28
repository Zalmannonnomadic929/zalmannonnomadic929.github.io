// -------------------------------------------------
// MQTT connection (HiveMQ public broker over WebSockets)
// -------------------------------------------------
const brokerUrl = 'ws://broker.hivemq.com:8000/mqtt';   // <-- use ws:// for local testing
const clientId = 'webclient_' + Math.random().toString(16).substr(2, 8);


let mqttClient = null;

// -------------------------------------------------
// UI helpers
// -------------------------------------------------
function setStatus(txt, colour = '#fffa') {
  const el = document.getElementById('status');
  el.textContent = txt;
  el.style.color = colour;
}

// enable / disable all action buttons
function setButtonsEnabled(enabled) {
  document.getElementById('registerBtn').disabled = !enabled;
  document.getElementById('enrollBtn').disabled = !enabled;
  document.getElementById('verifyBtn').disabled = !enabled;
  document.getElementById('deleteBtn').disabled = !enabled;
}

// -------------------------------------------------
// Initialise MQTT
// -------------------------------------------------
function initMqtt() {
  mqttClient = mqtt.connect(brokerUrl, { clientId });

  mqttClient.on('connect', () => {
    console.log('✅ MQTT connected');
    setStatus('Connected to broker', 'lime');
    setButtonsEnabled(true);
    // Subscribe to the three result topics
    mqttClient.subscribe('biometric/fingerprint/enrolled');
    mqttClient.subscribe('biometric/fingerprint/deleted');
    mqttClient.subscribe('biometric/fingerprint/verified');
  });

  mqttClient.on('disconnect', () => {
    console.warn('⚠ MQTT disconnected');
    setStatus('MQTT disconnected', 'red');
    setButtonsEnabled(false);
  });

  mqttClient.on('error', err => {
    console.error('❌ MQTT error', err);
    setStatus('MQTT error', 'red');
    setButtonsEnabled(false);
  });

  mqttClient.on('message', (topic, payload) => {
    try {
      const data = JSON.parse(payload.toString());
      console.log('📩 MQTT message', topic, data);
      if (topic === 'biometric/fingerprint/enrolled') {
        if (data.success) setStatus(`✅ Enrolled ${data.name} (slot ${data.slot})`, 'lime');
        else setStatus(`❌ Enroll error: ${data.error || 'unknown'}`, 'red');
      } else if (topic === 'biometric/fingerprint/deleted') {
        if (data.success) setStatus(`✅ Deleted slot ${data.slot}`, 'lime');
        else setStatus(`❌ Delete error: ${data.error || 'unknown'}`, 'red');
      } else if (topic === 'biometric/fingerprint/verified') {
        if (data.success) setStatus(`✅ Verified ${data.studentId}`, 'lime');
        else setStatus('❌ No match', 'red');
      }
    } catch (e) {
      console.error('⚠ Invalid JSON payload', e);
    }
  });
}

// -------------------------------------------------
// Register student data (optional – kept for completeness)
// -------------------------------------------------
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

  if (mqttClient && mqttClient.connected) {
    mqttClient.publish('biometric/student/register', payload, { qos: 0 }, err => {
      if (err) setStatus('Publish failed', 'red');
      else setStatus('Student data sent', 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
// Enroll fingerprint button
// -------------------------------------------------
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

  if (mqttClient && mqttClient.connected) {
    setButtonsEnabled(false);
    mqttClient.publish('biometric/fingerprint/command', payload, { qos: 0 }, err => {
      setButtonsEnabled(true);
      if (err) setStatus('Enroll command failed', 'red');
      else setStatus('Enroll command sent – place finger on ESP32', 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
// Verify fingerprint button
// -------------------------------------------------
document.getElementById('verifyBtn').addEventListener('click', () => {
  const payload = JSON.stringify({ cmd: 'verify', ts: Date.now() });

  if (mqttClient && mqttClient.connected) {
    setButtonsEnabled(false);
    mqttClient.publish('biometric/fingerprint/command', payload, { qos: 0 }, err => {
      setButtonsEnabled(true);
      if (err) setStatus('Verify command failed', 'red');
      else setStatus('Verify command sent – place finger', 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
// Delete fingerprint button
// -------------------------------------------------
document.getElementById('deleteBtn').addEventListener('click', () => {
  const slotVal = document.getElementById('deleteSlot').value;
  const slot = parseInt(slotVal, 10);
  if (isNaN(slot) || slot < 0 || slot > 199) {
    setStatus('Enter a valid slot (0‑199) to delete', 'red');
    return;
  }

  const payload = JSON.stringify({ cmd: 'delete', slot, ts: Date.now() });

  if (mqttClient && mqttClient.connected) {
    setButtonsEnabled(false);
    mqttClient.publish('biometric/fingerprint/command', payload, { qos: 0 }, err => {
      setButtonsEnabled(true);
      if (err) setStatus('Delete command failed', 'red');
      else setStatus(`Delete command sent for slot ${slot}`, 'lime');
    });
  } else {
    setStatus('MQTT not connected', 'orange');
  }
});

// -------------------------------------------------
// Start everything
// -------------------------------------------------
setButtonsEnabled(false);   // disable until MQTT is up
initMqtt();