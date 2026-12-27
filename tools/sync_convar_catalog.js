#!/usr/bin/env node
'use strict';

const fs = require('node:fs');
const path = require('node:path');

function parseSteamInf(text) {
  const info = { client_version: 0, source_revision: 0, version_date: '' };
  for (const rawLine of text.split(/\r?\n/)) {
    const line = rawLine.trim();
    const eq = line.indexOf('=');
    if (eq === -1) continue;
    const k = line.slice(0, eq).trim();
    const v = line.slice(eq + 1).trim();
    if (k === 'ClientVersion') info.client_version = Number.parseInt(v, 10) || 0;
    else if (k === 'SourceRevision') info.source_revision = Number.parseInt(v, 10) || 0;
    else if (k === 'VersionDate') info.version_date = v;
  }
  return info;
}

function inferValueType(defaultValue) {
  const lower = defaultValue.toLowerCase();
  if (lower === 'true' || lower === 'false') return 'bool';
  if (/^-?\d+$/.test(defaultValue)) return 'int';
  if (/^-?\d+\.\d+([eE][-+]?\d+)?$/.test(defaultValue)) return 'float';
  if (defaultValue.startsWith('[') && defaultValue.endsWith(']')) return 'vector';
  return 'string';
}

function parseConVarsDump(dumpText) {
  const entries = [];
  const lines = dumpText.split(/\r?\n/);
  const headerRe = /^([A-Za-z0-9_.\-$]+)\s+(\[[^\]]*\]|"[^"]*"|[^\s(]+)\s*\(([^)]*)\)\s*$/;

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (!line || line[0] === '\t' || line[0] === ' ') continue;
    const m = headerRe.exec(line.trim());
    if (!m) continue;

    const name = m[1];
    const rawDefault = m[2].replace(/^"(.*)"$/, '$1');
    const rawMeta = m[3];

    let minVal = null;
    let maxVal = null;
    const flags = [];

    const tokens = rawMeta.split(/,\s*/);
    for (const part of tokens) {
      const trimmed = part.trim();
      if (!trimmed) continue;
      if (trimmed.startsWith('min:')) {
        const num = Number(trimmed.slice(4).trim());
        if (Number.isFinite(num)) minVal = num;
        continue;
      }
      if (trimmed.startsWith('max:')) {
        const num = Number(trimmed.slice(4).trim());
        if (Number.isFinite(num)) maxVal = num;
        continue;
      }
      for (const flag of trimmed.split(/\s+/)) {
        if (!flag) continue;
        if (flag === 'cmd') {
          flags.push('cmd');
        } else {
          flags.push(flag);
        }
      }
    }

    if (flags.includes('cmd')) continue;

    entries.push({
      name,
      value_type: inferValueType(rawDefault),
      default_value: rawDefault,
      min_value: minVal,
      max_value: maxVal,
      flags: Array.from(new Set(flags)),
    });
  }

  return entries;
}

function buildCatalog(rawEntries, policy, buildInfo) {
  const hardDeny = new Set(policy.hard_deny_convars || []);
  const placeboDead = new Set(policy.placebo_dead_convars || []);
  const caution = policy.caution_gated_convars || {};
  const ceilings = policy.safe_ceilings || {};
  const vtxtOnly = new Set(policy.video_txt_only_keys || []);
  const vtxtMirror = new Set(policy.video_txt_mirror_keys || []);

  const stats = {
    total: 0,
    safe: 0,
    hard_deny: 0,
    caution_gated: 0,
    blocked_engine: 0,
    archive: 0,
    cheat: 0,
    developmentonly: 0,
    release: 0,
    gameinfo_cannot_override: 0,
    placebo_excluded: 0,
  };

  const convars = {};
  for (const entry of rawEntries) {
    if (entry.name in convars) continue;
    const fset = new Set(entry.flags);
    stats.total++;
    if (fset.has('archive')) stats.archive++;
    if (fset.has('cheat')) stats.cheat++;
    if (fset.has('developmentonly')) stats.developmentonly++;
    if (fset.has('release')) stats.release++;
    if (fset.has('gameinfo_cannot_override')) stats.gameinfo_cannot_override++;

    let fairplayClass = 'SAFE';
    if (hardDeny.has(entry.name)) {
      fairplayClass = 'HARD_DENY';
      stats.hard_deny++;
    } else if (fset.has('cheat') || fset.has('gameinfo_cannot_override') || fset.has('replicated')) {
      fairplayClass = 'BLOCKED_ENGINE';
      stats.blocked_engine++;
    } else if (Object.prototype.hasOwnProperty.call(caution, entry.name)) {
      fairplayClass = 'CAUTION_GATED';
      stats.caution_gated++;
    } else {
      stats.safe++;
    }

    const targets = [];
    if (vtxtOnly.has(entry.name)) {
      targets.push('video.txt');
    } else if (fset.has('archive')) {
      targets.push('machine_convars.vcfg');
    } else {
      targets.push('gameinfo.gi');
      if (vtxtMirror.has(entry.name)) targets.push('video.txt');
    }

    const obj = {
      t: entry.value_type,
      d: entry.default_value,
      f: entry.flags,
      tg: targets,
      fp: fairplayClass,
    };
    if (entry.min_value !== null) obj.min = entry.min_value;
    if (entry.max_value !== null) obj.max = entry.max_value;
    if (Object.prototype.hasOwnProperty.call(ceilings, entry.name)) {
      obj.ceil = ceilings[entry.name];
    }
    if (placeboDead.has(entry.name)) {
      stats.placebo_excluded++;
    }
    convars[entry.name] = obj;
  }

  return {
    schema_version: 1,
    game_build: buildInfo,
    stats,
    convars,
  };
}

function main(argv) {
  const repoRoot = path.resolve(__dirname, '..');
  let dumpPath = null;
  let steamInfPath = null;
  let policyPath = path.join(repoRoot, 'data', 'fairplay_policy.json');
  let outPath = path.join(repoRoot, 'data', 'convar_catalog.json');

  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--dump' && argv[i + 1]) dumpPath = argv[++i];
    else if (argv[i] === '--steam-inf' && argv[i + 1]) steamInfPath = argv[++i];
    else if (argv[i] === '--policy' && argv[i + 1]) policyPath = argv[++i];
    else if (argv[i] === '--out' && argv[i + 1]) outPath = argv[++i];
  }

  if (!dumpPath) {
    console.error('Usage: sync_convar_catalog.js --dump <convars.txt> [--steam-inf <steam.inf>] [--policy <policy.json>] [--out <catalog.json>]');
    process.exit(2);
  }

  const dumpText = fs.readFileSync(dumpPath, 'utf8');
  const policy = JSON.parse(fs.readFileSync(policyPath, 'utf8'));
  const buildInfo = steamInfPath && fs.existsSync(steamInfPath)
    ? parseSteamInf(fs.readFileSync(steamInfPath, 'utf8'))
    : { client_version: 0, source_revision: 0, version_date: '' };

  const entries = parseConVarsDump(dumpText);
  const catalog = buildCatalog(entries, policy, buildInfo);

  fs.mkdirSync(path.dirname(outPath), { recursive: true });
  fs.writeFileSync(outPath, JSON.stringify(catalog) + '\n', 'utf8');
  console.log(`Generated ${outPath}: ${catalog.stats.total} convars (build ${buildInfo.client_version}, rev ${buildInfo.source_revision})`);
}

if (require.main === module) {
  main(process.argv.slice(2));
}

module.exports = { parseSteamInf, parseConVarsDump, buildCatalog };
