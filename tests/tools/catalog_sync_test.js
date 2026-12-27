'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { parseSteamInf, parseConVarsDump, buildCatalog } = require('../../tools/sync_convar_catalog.js');
const { generate } = require('../../tools/embed_ui.js');

const repoRoot = path.resolve(__dirname, '../..');

test('parseConVarsDump handles scalars, vectors, min/max, and flags', () => {
  const dump = [
    'r_texture_stream_mip_bias 0 (developmentonly defensive)',
    '\tBiases mip level',
    'volume_fog_width 240 (min: 64, max: 1024, developmentonly defensive)',
    '\tWidth of volume fog texture',
    'lb_override_barn_light_fade_sizes [0.05, 0.025] (developmentonly cheat gameinfo_cannot_override)',
    '\tVector override',
    'enable_boneflex true (clientdll archive)',
    '\t<no description>',
    'quit 0 (cmd)',
    '\tExit',
  ].join('\n');

  const entries = parseConVarsDump(dump);
  assert.equal(entries.length, 4);
  assert.equal(entries[1].min_value, 64);
  assert.equal(entries[1].max_value, 1024);
  assert.equal(entries[2].value_type, 'vector');
  assert.ok(entries[2].flags.includes('gameinfo_cannot_override'));
  assert.equal(entries[3].value_type, 'bool');

  const policy = JSON.parse(fs.readFileSync(path.join(repoRoot, 'data/fairplay_policy.json'), 'utf8'));
  const cat = buildCatalog(entries, policy, parseSteamInf('ClientVersion=6965\nSourceRevision=11368517\n'));
  assert.equal(cat.game_build.client_version, 6965);
  assert.equal(cat.convars.enable_boneflex.tg[0], 'machine_convars.vcfg');
  assert.equal(cat.convars.lb_override_barn_light_fade_sizes.fp, 'BLOCKED_ENGINE');
});

test('shipped catalog and presets pass structural invariants', () => {
  const cat = JSON.parse(fs.readFileSync(path.join(repoRoot, 'data/convar_catalog.json'), 'utf8'));
  assert.equal(cat.game_build.client_version, 6965);
  assert.equal(cat.stats.total, 4927);
  assert.equal(cat.stats.gameinfo_cannot_override, 127);
  assert.equal(cat.stats.archive, 437);

  for (const name of ['competitivo', 'leve', 'ultra_leve', 'potato_igpu']) {
    const p = JSON.parse(fs.readFileSync(path.join(repoRoot, 'data/presets', `${name}.json`), 'utf8'));
    assert.ok(!('cl_ragdoll_limit' in p.convars), `${name} must not include cl_ragdoll_limit`);
    assert.ok(Number(p.convars.r_particle_max_detail_level) >= 1, `${name} detail level >= 1`);
    assert.ok(Number(p.convars.r_texture_stream_mip_bias) <= 4, `${name} mip_bias <= 4`);
  }
});

test('embed_ui generates current EmbeddedUiAssets.cpp', () => {
  const outPath = path.join(repoRoot, 'src/platform/windows/EmbeddedUiAssets.cpp');
  const expected = generate();
  const actual = fs.readFileSync(outPath, 'utf8');
  assert.equal(actual, expected);
});
