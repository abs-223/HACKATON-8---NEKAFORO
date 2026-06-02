// ═══════════════════════════════════════════════════════════════
//  NEKAFORO — dashboard.js
//  Communication avec ESP32 via HTTP (Access Point WiFi)
//  L'ESP32 expose des routes REST sur http://192.168.4.1
// ═══════════════════════════════════════════════════════════════

// ── CONFIG ──────────────────────────────────────────────────────
const ESP32_IP   = 'http://192.168.4.1'; // IP par défaut de l'ESP32 en mode AP
const POLL_MS    = 2000;                  // Intervalle de polling (ms)

// ── AUTH GUARD ───────────────────────────────────────────────────
const currentUser = sessionStorage.getItem('nkf_user') || 'Utilisateur';
document.getElementById('usernameDisplay').textContent = currentUser;

function logout() {
  sessionStorage.removeItem('nkf_user');
  window.location.href = 'login.html';
}

// ── HORLOGE ──────────────────────────────────────────────────────
function updateClock() {
  const now = new Date();
  document.getElementById('live-time').textContent =
    now.toLocaleDateString('fr-FR') + ' ' + now.toLocaleTimeString('fr-FR');
}
updateClock();
setInterval(updateClock, 1000);

// ── ÉTAT LOCAL ───────────────────────────────────────────────────
//  index 0,1,2 = Parcelles 1,2,3  |  index 3 = Cuve
const parcellesData = [
  { id: 0, name: 'Parcelle 1', isCuve: false, humidity: null, water: 0, state: 'off', targetHumidity: null },
  { id: 1, name: 'Parcelle 2', isCuve: false, humidity: null, water: 0, state: 'off', targetHumidity: null },
  { id: 2, name: 'Parcelle 3', isCuve: false, humidity: null, water: 0, state: 'off', targetHumidity: null },
  { id: 3, name: 'Cuve',       isCuve: true,  level: null,             state: 'off', targetLevel: null     },
];

const stateLabels = {
  on:   'Pompe EN MARCHE',
  off:  'Pompe ARRETEE',
  auto: 'Mode AUTOMATIQUE',
};

// ── CONNEXION ESP32 ──────────────────────────────────────────────
let isOnline = false;

function setConnStatus(online) {
  isOnline = online;
  const dot   = document.getElementById('connDot');
  const label = document.getElementById('connLabel');
  const bar   = document.getElementById('esp32Status');
  if (online) {
    dot.className   = 'conn-dot online';
    label.textContent = 'ESP32 connecte';
    bar.textContent   = 'ESP32 : connecte';
  } else {
    dot.className   = 'conn-dot offline';
    label.textContent = 'ESP32 hors ligne';
    bar.textContent   = 'ESP32 : hors ligne — verifiez le WiFi NEKAFORO';
  }
}

// ── FETCH HELPER ─────────────────────────────────────────────────
async function espFetch(path, options = {}) {
  try {
    const res = await fetch(ESP32_IP + path, {
      ...options,
      headers: { 'Content-Type': 'application/json', ...(options.headers || {}) },
      signal: AbortSignal.timeout(3000),
    });
    if (!res.ok) throw new Error('HTTP ' + res.status);
    return await res.json();
  } catch (e) {
    setConnStatus(false);
    throw e;
  }
}

// ── POLLING DES CAPTEURS ─────────────────────────────────────────
// Route GET /status → JSON avec toutes les données capteurs
// Format attendu :
// {
//   "humidity": [42, 67, 55],       // % humidité parcelles 1-3
//   "water":    [3.2, 1.8, 4.1],    // litres consommés parcelles 1-3
//   "cuve":     72,                  // % niveau cuve
//   "pumps":    [0, 0, 0, 0]        // état pompes (0=off,1=on,2=auto)
// }

async function pollStatus() {
  try {
    const data = await espFetch('/status');
    setConnStatus(true);

    // Mise à jour humidité et eau (parcelles 0-2)
    for (let i = 0; i < 3; i++) {
      parcellesData[i].humidity = data.humidity[i];
      parcellesData[i].water    = data.water[i];

      // Mode AUTO : vérifier si seuil atteint
      if (parcellesData[i].state === 'auto' && parcellesData[i].targetHumidity !== null) {
        if (data.humidity[i] >= parcellesData[i].targetHumidity) {
          // Seuil atteint → éteindre pompe (ne se rallumera pas seule)
          parcellesData[i].state         = 'off';
          parcellesData[i].targetHumidity = null;
          await sendPumpCommand(i, 'off');
          addAlert('info', 'info', `Parcelle ${i+1} : seuil ${data.humidity[i]}% atteint. Pompe arretee.`);
        }
      }

      // Mode AUTO cuve : vérifier si seuil atteint
      if (parcellesData[3].state === 'auto' && parcellesData[3].targetLevel !== null) {
        if (data.cuve >= parcellesData[3].targetLevel) {
          parcellesData[3].state       = 'off';
          parcellesData[3].targetLevel = null;
          await sendPumpCommand(3, 'off');
          addAlert('info', 'info', `Cuve : niveau ${data.cuve}% atteint. Pompe de remplissage arretee.`);
        }
      }

      // Alerte humidité basse (<30%)
      if (data.humidity[i] !== null && data.humidity[i] < 30) {
        const key = `low_hum_${i}`;
        if (!recentAlerts.has(key)) {
          recentAlerts.set(key, Date.now());
          const lvl = data.humidity[i] < 20 ? 'danger' : 'warning';
          addAlert(lvl, lvl, `Parcelle ${i+1} : Humidite ${lvl === 'danger' ? 'critique' : 'basse'} (${data.humidity[i]}%)`);
        }
      } else {
        recentAlerts.delete(`low_hum_${i}`);
      }

      updateCardData(i);
    }

    // Cuve
    parcellesData[3].level = data.cuve;
    if (data.cuve !== null && data.cuve < 20) {
      if (!recentAlerts.has('cuve_low')) {
        recentAlerts.set('cuve_low', Date.now());
        addAlert('warning', 'warning', `Cuve : niveau bas (${data.cuve}%)`);
      }
    } else {
      recentAlerts.delete('cuve_low');
    }
    updateCuveCard();

    // Mise à jour histogramme
    updateChart(data.humidity, data.water);

  } catch (_) {
    // setConnStatus(false) déjà appelé dans espFetch
  }
}

// Anti-spam alertes (même alerte max 1× par 5 min)
const recentAlerts = new Map();
setInterval(() => {
  const now = Date.now();
  for (const [k, t] of recentAlerts) {
    if (now - t > 5 * 60 * 1000) recentAlerts.delete(k);
  }
}, 60000);

// ── COMMANDE POMPE ───────────────────────────────────────────────
// Route POST /pump  → body: { "pump": 0-3, "cmd": "on"|"off"|"auto" }
async function sendPumpCommand(idx, cmd) {
  try {
    await espFetch('/pump', {
      method: 'POST',
      body: JSON.stringify({ pump: idx, cmd }),
    });
  } catch (e) {
    addAlert('danger', 'danger', `Erreur commande pompe ${idx+1} : pas de reponse ESP32`);
  }
}

// ── LOGIQUE BOUTONS POMPE ────────────────────────────────────────
let pendingAutoIdx    = null;
let pendingCuveAuto   = false;

function setPumpState(idx, newState) {
  if (newState === 'auto') {
    if (idx === 3) {
      // Modal Cuve
      document.getElementById('modalCurrentLevel').textContent =
        parcellesData[3].level !== null ? parcellesData[3].level + '%' : '—';
      document.getElementById('cuveTargetInput').value = '';
      document.getElementById('cuveAutoModal').classList.add('open');
      document.getElementById('cuveTargetInput').focus();
    } else {
      // Modal Parcelle
      pendingAutoIdx = idx;
      document.getElementById('autoModalName').textContent = parcellesData[idx].name;
      document.getElementById('modalCurrentHumidity').textContent =
        parcellesData[idx].humidity !== null ? parcellesData[idx].humidity + '%' : '—';
      document.getElementById('humidityTargetInput').value = '';
      document.getElementById('autoModal').classList.add('open');
      document.getElementById('humidityTargetInput').focus();
    }
    return;
  }
  applyPumpState(idx, newState);
}

function applyPumpState(idx, newState) {
  const prev = parcellesData[idx].state;
  parcellesData[idx].state = newState;
  if (newState !== 'auto') parcellesData[idx].targetHumidity = null;

  // Mise à jour UI
  const cards = document.querySelectorAll('.parcelle-card');
  if (!cards[idx]) return;
  const card = cards[idx];

  card.querySelectorAll('.btn-pump').forEach(btn => {
    btn.classList.remove('active');
    if (btn.dataset.state === newState) btn.classList.add('active');
  });
  const light = card.querySelector('.indicator-light');
  const text  = card.querySelector('.indicator-text strong');
  if (light) { light.className = 'indicator-light ' + newState; }
  if (text)  { text.textContent = stateLabels[newState]; }

  // Mise à jour badge cible
  updateTargetBadge(idx);

  // Alerte changement d'état
  if (prev !== newState) {
    const nom = parcellesData[idx].name;
    if (newState === 'off' && prev === 'on')   addAlert('info', 'info', `${nom} : pompe arretee.`);
    if (newState === 'on')                     addAlert('info', 'info', `${nom} : pompe mise en marche.`);
  }

  // Envoyer commande ESP32
  sendPumpCommand(idx, newState);
}

// ── MODAL PARCELLE AUTO ──────────────────────────────────────────
function closeAutoModal() {
  document.getElementById('autoModal').classList.remove('open');
  pendingAutoIdx = null;
}

function confirmAutoMode() {
  const val = parseInt(document.getElementById('humidityTargetInput').value, 10);
  if (isNaN(val) || val < 1 || val > 100) {
    document.getElementById('humidityTargetInput').focus();
    return;
  }
  const idx = pendingAutoIdx;
  parcellesData[idx].targetHumidity = val;
  closeAutoModal();
  applyPumpState(idx, 'auto');
  updateTargetBadge(idx);
  addAlert('info', 'info', `${parcellesData[idx].name} : mode AUTO actif — cible ${val}% d'humidite.`);
}

document.getElementById('autoModal').addEventListener('click', e => {
  if (e.target === document.getElementById('autoModal')) closeAutoModal();
});
document.getElementById('humidityTargetInput').addEventListener('keydown', e => {
  if (e.key === 'Enter')  confirmAutoMode();
  if (e.key === 'Escape') closeAutoModal();
});

// ── MODAL CUVE AUTO ──────────────────────────────────────────────
function closeCuveAutoModal() {
  document.getElementById('cuveAutoModal').classList.remove('open');
}

function confirmCuveAutoMode() {
  const val = parseInt(document.getElementById('cuveTargetInput').value, 10);
  if (isNaN(val) || val < 1 || val > 100) {
    document.getElementById('cuveTargetInput').focus();
    return;
  }
  parcellesData[3].targetLevel = val;
  closeCuveAutoModal();
  applyPumpState(3, 'auto');
  addAlert('info', 'info', `Cuve : mode AUTO actif — remplissage jusqu'a ${val}%.`);
}

document.getElementById('cuveAutoModal').addEventListener('click', e => {
  if (e.target === document.getElementById('cuveAutoModal')) closeCuveAutoModal();
});
document.getElementById('cuveTargetInput').addEventListener('keydown', e => {
  if (e.key === 'Enter')  confirmCuveAutoMode();
  if (e.key === 'Escape') closeCuveAutoModal();
});

// ── MISE À JOUR UI CARTES ────────────────────────────────────────
function updateTargetBadge(idx) {
  const badge = document.getElementById('target-badge-' + idx);
  if (!badge) return;
  const p = parcellesData[idx];
  if (p.state === 'auto') {
    if (p.isCuve && p.targetLevel !== null) {
      badge.textContent = 'Cible : ' + p.targetLevel + '%';
      badge.style.display = 'inline-block';
    } else if (!p.isCuve && p.targetHumidity !== null) {
      badge.textContent = 'Cible : ' + p.targetHumidity + '%';
      badge.style.display = 'inline-block';
    }
  } else {
    badge.style.display = 'none';
  }
}

function updateCardData(i) {
  const p = parcellesData[i];
  const humEl   = document.getElementById('humidity-val-' + i);
  const waterEl = document.getElementById('water-val-' + i);
  if (humEl)   humEl.textContent   = p.humidity !== null ? p.humidity + '%' : '—';
  if (waterEl) waterEl.textContent = p.water    !== null ? p.water.toFixed(1) + ' L' : '—';
}

function updateCuveCard() {
  const p   = parcellesData[3];
  const lvl = p.level;
  const valEl  = document.getElementById('cuve-level-val');
  const fill   = document.getElementById('cuve-level-fill');
  if (valEl) valEl.textContent = lvl !== null ? lvl + '%' : '—';
  if (fill && lvl !== null) {
    fill.style.width = Math.min(lvl, 100) + '%';
    fill.className = 'cuve-level-fill ' + (lvl >= 60 ? 'high' : lvl >= 30 ? 'medium' : 'low');
  }
}

// ── RENDU DES CARTES ─────────────────────────────────────────────
function pumpIcon() {
  return `<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><path d="M12 2.69l5.66 5.66a8 8 0 1 1-11.31 0z"/></svg>`;
}
function cuveIcon() {
  return `<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="3" width="18" height="18" rx="3"/><path d="M3 9h18M3 15h18"/></svg>`;
}

function renderParcelles() {
  const grid = document.getElementById('parcellesGrid');
  grid.innerHTML = parcellesData.map((p, i) => {
    if (p.isCuve) {
      // ── Carte CUVE ──
      return `
        <div class="parcelle-card cuve-card">
          <div class="parcelle-header">
            <div class="parcelle-name">Cuve</div>
            <div class="parcelle-badge">RESERVOIR</div>
          </div>

          <div class="water-info">
            ${cuveIcon()}
            Niveau de remplissage :&nbsp;
            <span class="value" id="cuve-level-val">—</span>
            <span class="target-badge" id="target-badge-3" style="display:none"></span>
          </div>
          <div class="cuve-level-bar">
            <div class="cuve-level-fill" id="cuve-level-fill"></div>
          </div>
          <div style="margin-bottom:18px;"></div>

          <div class="controls-label">Controle pompe remplissage</div>
          <div class="controls">
            <button class="btn-pump on  ${p.state==='on'   ?'active':''}" data-state="on"   onclick="setPumpState(3,'on')">ON</button>
            <button class="btn-pump off ${p.state==='off'  ?'active':''}" data-state="off"  onclick="setPumpState(3,'off')">OFF</button>
            <button class="btn-pump auto ${p.state==='auto'?'active':''}" data-state="auto" onclick="setPumpState(3,'auto')">AUTO</button>
          </div>

          <div class="status-indicator">
            <div class="indicator-light ${p.state}"></div>
            <div class="indicator-text">Statut : <strong>${stateLabels[p.state]}</strong></div>
          </div>
        </div>`;
    } else {
      // ── Carte PARCELLE ──
      return `
        <div class="parcelle-card">
          <div class="parcelle-header">
            <div class="parcelle-name">${p.name}</div>
            <div class="parcelle-badge">GOUTTE-A-GOUTTE</div>
          </div>

          <div class="water-info">
            ${pumpIcon()}
            Humidite sol :&nbsp;<span class="value" id="humidity-val-${i}">—</span>
            <span class="target-badge" id="target-badge-${i}" style="display:none"></span>
          </div>
          <div class="water-info" style="margin-top:-12px;">
            ${pumpIcon()}
            Consommation eau :&nbsp;<span class="value" id="water-val-${i}">—</span>
          </div>

          <div class="controls-label">Controle pompe</div>
          <div class="controls">
            <button class="btn-pump on  ${p.state==='on'   ?'active':''}" data-state="on"   onclick="setPumpState(${i},'on')">ON</button>
            <button class="btn-pump off ${p.state==='off'  ?'active':''}" data-state="off"  onclick="setPumpState(${i},'off')">OFF</button>
            <button class="btn-pump auto ${p.state==='auto'?'active':''}" data-state="auto" onclick="setPumpState(${i},'auto')">AUTO</button>
          </div>

          <div class="status-indicator">
            <div class="indicator-light ${p.state}"></div>
            <div class="indicator-text">Statut : <strong>${stateLabels[p.state]}</strong></div>
          </div>
        </div>`;
    }
  }).join('');
}
renderParcelles();

// ── ALERTES ──────────────────────────────────────────────────────
function alertIconSVG(type) {
  if (type === 'warning') return `<svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><path d="M10.29 3.86L1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z"/><line x1="12" y1="9" x2="12" y2="13"/><line x1="12" y1="17" x2="12.01" y2="17"/></svg>`;
  if (type === 'danger')  return `<svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><line x1="12" y1="8" x2="12" y2="12"/><line x1="12" y1="16" x2="12.01" y2="16"/></svg>`;
  return `<svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="10"/><line x1="12" y1="16" x2="12" y2="12"/><line x1="12" y1="8" x2="12.01" y2="8"/></svg>`;
}

function addAlert(type, icon, msg) {
  const list = document.getElementById('alertsList');
  const now  = new Date().toLocaleTimeString('fr-FR');
  const el   = document.createElement('div');
  el.className = `alert-item ${type}`;
  el.innerHTML = `
    <div class="alert-icon">${alertIconSVG(type)}</div>
    <div class="alert-content">
      <div class="alert-msg">${msg}</div>
      <div class="alert-time">${now}</div>
    </div>`;
  list.prepend(el);
  // Limiter à 30 alertes
  while (list.children.length > 30) list.removeChild(list.lastChild);
}

// Message de démarrage
addAlert('info', 'info', 'Dashboard demarre — connexion ESP32 en cours...');

// ── HISTOGRAMME ──────────────────────────────────────────────────
let humidityData = [0, 0, 0];
let waterData    = [0, 0, 0];
let currentMode  = 'humidity';

const ctx = document.getElementById('myChart').getContext('2d');
const chartConfig = {
  type: 'bar',
  data: {
    labels: ['Parcelle 1', 'Parcelle 2', 'Parcelle 3'],
    datasets: [{
      label: 'Humidite (%)',
      data: humidityData,
      backgroundColor: ['rgba(82,183,136,0.75)', 'rgba(82,183,136,0.55)', 'rgba(82,183,136,0.85)'],
      borderColor:     ['rgba(45,106,79,0.9)',   'rgba(45,106,79,0.6)',   'rgba(45,106,79,1)'  ],
      borderWidth: 2,
      borderRadius: 8,
      borderSkipped: false,
    }]
  },
  options: {
    responsive: true,
    maintainAspectRatio: false,
    plugins: {
      legend: { display: false },
      tooltip: {
        backgroundColor: 'rgba(26,58,42,0.92)',
        titleColor: '#95d5b2',
        bodyColor: '#f8f5ee',
        padding: 12,
        cornerRadius: 10,
        callbacks: {
          label: c => ` ${c.parsed.y} ${currentMode === 'humidity' ? '%' : 'L'}`
        }
      }
    },
    scales: {
      x: {
        grid: { display: false },
        ticks: { font: { family: 'Sora', size: 12, weight: '600' }, color: '#6b8c78' }
      },
      y: {
        beginAtZero: true,
        max: 100,
        grid: { color: 'rgba(45,106,79,0.07)' },
        ticks: {
          font: { family: 'Space Mono', size: 11 },
          color: '#6b8c78',
          callback: v => v + (currentMode === 'humidity' ? '%' : 'L')
        }
      }
    },
    animation: { duration: 500, easing: 'easeInOutQuart' }
  }
};
const myChart = new Chart(ctx, chartConfig);

function updateChart(humidity, water) {
  humidityData = humidity || humidityData;
  waterData    = water    || waterData;
  myChart.data.datasets[0].data = currentMode === 'humidity' ? humidityData : waterData;
  myChart.options.scales.y.max  = currentMode === 'humidity' ? 100 : Math.max(30, ...waterData) * 1.2;
  myChart.update('none'); // 'none' = pas d'animation à chaque poll
}

function switchChart(mode) {
  currentMode = mode;
  document.getElementById('toggleHumidity').classList.toggle('active', mode === 'humidity');
  document.getElementById('toggleWater').classList.toggle('active', mode === 'water');
  myChart.data.datasets[0].label = mode === 'humidity' ? 'Humidite (%)' : 'Eau consommee (L)';
  myChart.data.datasets[0].data  = mode === 'humidity' ? humidityData : waterData;
  myChart.options.scales.y.max   = mode === 'humidity' ? 100 : Math.max(30, ...waterData) * 1.2;
  myChart.update();
}

// ── DÉMARRAGE POLLING ────────────────────────────────────────────
pollStatus();
setInterval(pollStatus, POLL_MS);
