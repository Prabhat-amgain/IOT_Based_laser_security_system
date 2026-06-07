const statusEl  = document.getElementById('status');
const messageEl = document.getElementById('message');
const stampEl   = document.getElementById('timestamp');
const logEl     = document.getElementById('log');
const cardEl    = document.getElementById('alert-card');

function triggerAlert() {
  const now = new Date().toLocaleTimeString();
  statusEl.textContent = 'ALERT';
  statusEl.className = 'status alert';
  messageEl.textContent = 'INTRUDER DETECTED!';
  cardEl.style.border = '1px solid red';
  stampEl.textContent = now;
  const li = document.createElement('li');
  li.textContent = '[' + now + '] Intrusion detected';
  li.className = 'alert-entry';
  logEl.prepend(li);
  setTimeout(clearAlert, 3000);
}

function clearAlert() {
  statusEl.textContent = 'SECURE';
  statusEl.className = 'status safe';
  messageEl.textContent = 'No intrusion detected';
  cardEl.style.border = '1px solid #333';
}

// Demo simulation — remove in production
setInterval(triggerAlert, 8000);
