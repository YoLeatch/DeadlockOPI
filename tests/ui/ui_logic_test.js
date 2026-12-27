'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const ui = require('../../ui/app.js');

test('UI ships all 4 presets and default VAC-safe layers', () => {
  assert.equal(ui.DEFAULT_PRESETS.length, 4);
  const ids = ui.DEFAULT_PRESETS.map((p) => p.id);
  assert.deepEqual(ids, ['competitivo', 'leve', 'ultra_leve', 'potato_igpu']);
  const tier0 = ui.DEFAULT_LAYERS.find((l) => l.id === 'tier0_configs');
  assert.equal(tier0.enabled, true);
  assert.equal(tier0.experimental, false);
  const tier2 = ui.DEFAULT_LAYERS.find((l) => l.id === 'tier2_vpk');
  assert.equal(tier2.enabled, false);
  assert.equal(tier2.experimental, false);
  assert.equal(Boolean(tier2.disabled), false);
  const tier3 = ui.DEFAULT_LAYERS.find((l) => l.id === 'tier3_vk_layer');
  assert.equal(tier3.enabled, false);
  assert.equal(tier3.experimental, true);
  assert.equal(Boolean(tier3.disabled), false);
});

test('sanitizeScorecardForPreview strips sensitive fields and paths', () => {
  const dirty = {
    schema_version: 1,
    deadlock_buildid: '6965',
    decision: 'KEEP',
    steam_id: '76561198012345678',
    username: 'Joao',
    install_path: 'C:\\Users\\Joao\\Deadlock',
    scenario_id: 'Bearer secret_token_here',
  };
  const clean = ui.sanitizeScorecardForPreview(dirty);
  assert.equal(clean.deadlock_buildid, '6965');
  assert.equal(clean.decision, 'KEEP');
  assert.equal('steam_id' in clean, false);
  assert.equal('username' in clean, false);
  assert.equal('install_path' in clean, false);
  assert.equal('scenario_id' in clean, false);
});

test('formatDelta and buildSparklinePoints work offline', () => {
  assert.equal(ui.formatDelta(12.34, '%'), '+12.3%');
  assert.equal(ui.formatDelta(-4.5, ' ms'), '-4.5 ms');
  assert.equal(ui.formatDelta(NaN, '%'), '—');
  const pts = ui.buildSparklinePoints([10, 15, 20], 200, 50);
  assert.equal(pts.split(' ').length, 3);
});
