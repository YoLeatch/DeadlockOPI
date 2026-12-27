(function () {
  'use strict';

  const VIEW_TITLES = {
    dashboard: 'Dashboard Diagnóstico',
    presets: 'Presets & Camadas',
    benchmark: 'Benchmark Antes / Depois',
    snapshots: 'Snapshots & Restaurar',
    privacy: 'Log de Patch & Privacidade',
  };

  const DEFAULT_PRESETS = [
    { id: 'competitivo', name: 'Competitivo', profiles: 'Perfil C', desc: 'Estabilidade de 1% low em 6v6 mantendo nitidez.' },
    { id: 'leve', name: 'Leve', profiles: 'Perfil B / C', desc: 'Alívio de CPU, partículas, sombras e UI.' },
    { id: 'ultra_leve', name: 'Ultra Leve', profiles: 'Perfil A / B', desc: '4 GB VRAM ou CPU antiga; telegraphs preservados.' },
    { id: 'potato_igpu', name: 'Potato / iGPU', profiles: 'Perfil A', desc: 'iGPU / 2 GB VRAM (teto seguro mip_bias <= 4).' },
  ];

  const DEFAULT_LAYERS = [
    { id: 'tier0_configs', label: 'Tier 0 — Configs Semânticas (gameinfo.gi + video.txt + machine_convars.vcfg)', badges: [{ text: 'VAC-Safe / Zero-Injection', cls: 'badge-green' }, { text: 'Mod Config', cls: 'badge-blue' }], enabled: true, experimental: false },
    { id: 'tier1_topology', label: 'Tier 1 — Topologia CPU (Soft CpuSets / EcoQoS off)', badges: [{ text: 'VAC-Safe / Zero-Injection', cls: 'badge-green' }, { text: 'Requer Admin', cls: 'badge-gray' }], enabled: false, experimental: false },
    { id: 'tier2_vpk', label: 'Tier 2 — Smart Local VPK (citadel/opi_addons/ — MIP Strip, LOD, VPCF, Panorama)', badges: [{ text: 'Mod Config', cls: 'badge-blue' }], enabled: false, experimental: false },
    { id: 'tier3_vk_layer', label: 'Tier 3 — VK_LAYER_DEADLOCK_OPI (Isolada + Teamfight Governor Render-Only + Kill-Switch)', badges: [{ text: 'Experimental', cls: 'badge-amber' }], enabled: false, experimental: true },
  ];

  const FORBIDDEN_RE = /(7656119\d{10}|[A-Za-z]:\\Users\\|\/home\/[^/\s]+|Bearer\s+\S+|GH_TOKEN|ghp_\w+|tunnel_token)/i;

  function sanitizeScorecardForPreview(raw) {
    const topAllow = new Set([
      'schema_version', 'deadlock_buildid', 'benchmark_mode', 'scenario_id',
      'warmup_discarded', 'abba_verified', 'thermal_invalidated', 'layers_tested',
      'baseline', 'candidate', 'delta', 'bottleneck_before', 'bottleneck_after',
      'decision', 'hardware_class',
    ]);
    const clean = {};
    for (const [k, v] of Object.entries(raw || {})) {
      if (!topAllow.has(k)) continue;
      if (typeof v === 'string' && FORBIDDEN_RE.test(v)) continue;
      clean[k] = v;
    }
    return clean;
  }

  function formatDelta(val, suffix) {
    if (typeof val !== 'number' || !Number.isFinite(val)) return '—';
    const sign = val > 0 ? '+' : '';
    return `${sign}${val.toFixed(1)}${suffix}`;
  }

  function buildSparklinePoints(values, width, height) {
    if (!Array.isArray(values) || values.length === 0) return '';
    const min = Math.min(...values);
    const max = Math.max(...values);
    const span = max - min || 1;
    return values.map((v, idx) => {
      const x = values.length === 1 ? width / 2 : (idx / (values.length - 1)) * width;
      const y = height - 6 - ((v - min) / span) * (height - 12);
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    }).join(' ');
  }

  const state = {
    selectedPreset: 'competitivo',
    recommendedPreset: 'competitivo',
    layers: DEFAULT_LAYERS.map((l) => ({ ...l })),
    hardware: {
      cpu: 'Detectando…',
      gpu: 'Detectando…',
      vram_mb: 0,
      ram_mb: 0,
      profile_code: 'C',
      warnings: [],
    },
    lastScorecard: null,
    snapshots: [],
  };

  function hasWebViewBridge() {
    return typeof window !== 'undefined' &&
      /^https?:$/.test(window.location.protocol) &&
      Boolean(window.chrome && window.chrome.webview);
  }

  function postHostMessage(payload) {
    if (hasWebViewBridge()) {
      window.chrome.webview.postMessage(payload);
    }
  }

  function setStatus(msg) {
    const el = document.getElementById('status-log');
    if (el) el.textContent = msg;
  }

  function switchView(viewId) {
    document.querySelectorAll('.nav-btn').forEach((b) => b.classList.toggle('active', b.dataset.view === viewId));
    document.querySelectorAll('.view').forEach((v) => v.classList.toggle('active', v.id === `view-${viewId}`));
    const title = document.getElementById('view-title');
    if (title) title.textContent = VIEW_TITLES[viewId] || 'DeadlockOPI';
  }

  function renderHardware() {
    const dl = document.getElementById('hw-summary');
    if (!dl) return;
    dl.innerHTML = '';
    const rows = [
      ['CPU', state.hardware.cpu],
      ['GPU', state.hardware.gpu],
      ['VRAM', state.hardware.vram_mb ? `${state.hardware.vram_mb} MB` : '—'],
      ['RAM', state.hardware.ram_mb ? `${state.hardware.ram_mb} MB` : '—'],
      ['Perfil', `Perfil ${state.hardware.profile_code}`],
    ];
    for (const [k, v] of rows) {
      const dt = document.createElement('dt');
      dt.textContent = k;
      const dd = document.createElement('dd');
      dd.textContent = v;
      dl.appendChild(dt);
      dl.appendChild(dd);
    }
    const warn = document.getElementById('hw-warnings');
    if (warn) warn.textContent = (state.hardware.warnings || []).join(' ');
  }

  function renderPresets() {
    const grid = document.getElementById('preset-grid');
    if (!grid) return;
    grid.innerHTML = '';
    for (const p of DEFAULT_PRESETS) {
      const btn = document.createElement('button');
      btn.className = 'preset-card' + (state.selectedPreset === p.id ? ' selected' : '');
      const recBadge = state.recommendedPreset === p.id ? '<span class="badge badge-green">Recomendado</span>' : '';
      btn.innerHTML = `${recBadge}<strong>${p.name}</strong><span class="small muted">${p.profiles}</span><span class="small muted">${p.desc}</span>`;
      btn.addEventListener('click', () => {
        state.selectedPreset = p.id;
        renderPresets();
      });
      grid.appendChild(btn);
    }
  }

  function renderLayers() {
    const list = document.getElementById('layer-list');
    if (!list) return;
    list.innerHTML = '';
    for (const layer of state.layers) {
      const row = document.createElement('div');
      row.className = 'layer-item';
      const meta = document.createElement('div');
      meta.className = 'layer-meta';
      const title = document.createElement('strong');
      title.textContent = layer.label;
      const badges = document.createElement('div');
      badges.className = 'badges-row';
      for (const b of layer.badges) {
        const sp = document.createElement('span');
        sp.className = `badge ${b.cls}`;
        sp.textContent = b.text;
        badges.appendChild(sp);
      }
      meta.appendChild(title);
      meta.appendChild(badges);

      const chk = document.createElement('input');
      chk.type = 'checkbox';
      chk.checked = Boolean(layer.enabled);
      chk.disabled = Boolean(layer.disabled);
      chk.addEventListener('change', () => {
        if (chk.checked && layer.experimental) {
          chk.checked = false;
          openRiskModal('Camada Experimental exige confirmação', 'Esta camada pode ser afetada por futuras ativações de VAC / -trusted. Ela possui Kill-Switch automático.', () => {
            layer.enabled = true;
            chk.checked = true;
          });
        } else {
          layer.enabled = chk.checked;
        }
      });

      row.appendChild(meta);
      row.appendChild(chk);
      list.appendChild(row);
    }
  }

  function renderSparkline(values) {
    const svg = document.getElementById('decay-sparkline');
    if (!svg) return;
    const pts = buildSparklinePoints(values, 260, 56);
    svg.innerHTML = pts ? `<polyline fill="none" stroke="#4c8dff" stroke-width="2" points="${pts}" />` : '';
  }

  function renderSnapshots() {
    const container = document.getElementById('snapshot-list');
    if (!container) return;
    container.innerHTML = '';
    if (!state.snapshots.length) {
      container.innerHTML = '<p class="muted">Nenhum snapshot criado ainda.</p>';
      return;
    }
    for (const snap of state.snapshots) {
      const row = document.createElement('div');
      row.className = 'snapshot-row';
      row.innerHTML = `<div><strong>${snap.label || snap.tx_id}</strong><div class="small muted">${snap.tx_state} · build ${snap.steam_buildid || '—'}</div></div>`;
      const btn = document.createElement('button');
      btn.className = 'btn btn-secondary';
      btn.textContent = 'Restaurar';
      btn.addEventListener('click', () => postHostMessage({ type: 'restore', tx_id: snap.tx_id }));
      row.appendChild(btn);
      container.appendChild(row);
    }
  }

  let modalConfirmCb = null;
  function openRiskModal(title, body, onConfirm) {
    modalConfirmCb = onConfirm;
    document.getElementById('risk-modal-title').textContent = title;
    document.getElementById('risk-modal-body').textContent = body;
    document.getElementById('risk-modal').classList.remove('hidden');
  }

  function closeRiskModal() {
    document.getElementById('risk-modal').classList.add('hidden');
    modalConfirmCb = null;
  }

  function bindUi() {
    if (typeof document === 'undefined') return;
    document.querySelectorAll('.nav-btn').forEach((btn) => {
      btn.addEventListener('click', () => switchView(btn.dataset.view));
    });
    document.getElementById('risk-cancel')?.addEventListener('click', closeRiskModal);
    document.getElementById('risk-confirm')?.addEventListener('click', () => {
      if (modalConfirmCb) modalConfirmCb();
      closeRiskModal();
    });
    document.getElementById('btn-diagnose')?.addEventListener('click', () => {
      setStatus('Solicitando diagnóstico via PresentMon v2 / ETW…');
      postHostMessage({ type: 'diagnose' });
    });
    document.getElementById('btn-dry-run')?.addEventListener('click', () => {
      setStatus(`Simulando preset ${state.selectedPreset}…`);
      postHostMessage({ type: 'dry_run', preset_id: state.selectedPreset });
    });
    document.getElementById('btn-apply-preset')?.addEventListener('click', () => {
      setStatus(`Aplicando preset ${state.selectedPreset} com backup WAL…`);
      postHostMessage({ type: 'apply_preset', preset_id: state.selectedPreset });
    });
    document.getElementById('btn-global-restore')?.addEventListener('click', () => {
      setStatus('Restaurando estado Vanilla via SHA-256…');
      postHostMessage({ type: 'restore', tx_id: '' });
    });
    document.getElementById('btn-run-bench')?.addEventListener('click', () => {
      setStatus('Iniciando Auto-Tuning Wizard…');
      postHostMessage({ type: 'run_benchmark' });
    });
    document.getElementById('btn-preview-export')?.addEventListener('click', () => {
      const box = document.getElementById('export-preview');
      const cleaned = sanitizeScorecardForPreview(state.lastScorecard || {
        schema_version: 1,
        deadlock_buildid: '6965',
        benchmark_mode: 'replay_dem_semi_assisted',
        decision: 'KEEP',
        steam_id: '76561198012345678',
      });
      box.textContent = JSON.stringify(cleaned, null, 2);
      box.classList.remove('hidden');
      setStatus('Preview literal sanitizado gerado (nenhum ID ou caminho incluído).');
    });

    if (hasWebViewBridge()) {
      window.chrome.webview.addEventListener('message', (ev) => {
        const msg = ev.data || {};
        if (msg.type === 'state') {
          if (msg.hardware) {
            state.hardware = msg.hardware;
            state.recommendedPreset = msg.hardware.recommended_preset || state.recommendedPreset;
            renderHardware();
            renderPresets();
          }
          if (Array.isArray(msg.snapshots)) {
            state.snapshots = msg.snapshots;
            renderSnapshots();
          }
          if (msg.patch_status) {
            document.getElementById('patch-log').textContent = msg.patch_status;
          }
        } else if (msg.type === 'result') {
          const out = document.getElementById('apply-output');
          if (out) {
            out.textContent = JSON.stringify(msg.payload, null, 2);
            out.classList.remove('hidden');
          }
          setStatus(msg.message || 'Concluído.');
        }
      });
      postHostMessage({ type: 'ready' });
    }

    renderHardware();
    renderPresets();
    renderLayers();
    renderSnapshots();
    renderSparkline([12.0, 12.2, 12.8, 13.5, 14.9]);
  }

  if (typeof document !== 'undefined') {
    document.addEventListener('DOMContentLoaded', bindUi);
  }

  if (typeof module !== 'undefined' && module.exports) {
    module.exports = { sanitizeScorecardForPreview, formatDelta, buildSparklinePoints, DEFAULT_PRESETS, DEFAULT_LAYERS };
  }
})();
