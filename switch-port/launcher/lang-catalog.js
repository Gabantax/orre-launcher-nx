#!/usr/bin/env node
// Writes lang_catalog.h: the PC launcher's language packs for both games (src/language-packs.json, src/xd-language-packs.json:
// url, size, sha256, version), which the Switch launcher downloads at Play (launcher/src/host/net/langpack.c).
//   node launcher/lang-catalog.js <out folder>   (LAUNCHER_REPO as for gen.js; setup.sh build and orre run it)
'use strict';
const fs = require('fs'), path = require('path');
const SRC = path.join(process.env.LAUNCHER_REPO || path.dirname(path.dirname(__dirname)), 'src');
const out = process.argv[2];
if (!out) { console.error('usage: node launcher/lang-catalog.js <out folder>'); process.exit(1); }
const c = s => JSON.stringify(s);
const table = (name, file) => {
  const packs = require(path.join(SRC, file)).packs;
  for (const p of packs)
    if (!/^[a-z0-9_-]{1,31}$/i.test(p.code) || !/^https:\/\//.test(p.url) || !/^[0-9a-f]{64}$/.test(p.sha256) || !(p.size > 0))
      throw new Error(`${file}: bad entry ${p.code}`);
  return `static const LangPack ${name}[] = {\n` +
    packs.map(p => `    { ${[p.code, p.name, p.version, p.url, p.sha256].map(c).join(', ')}, ${p.size} },\n`).join('') +
    '    { 0 }\n};\n';
};
const text = '/* Made by launcher/lang-catalog.js from the PC launcher\'s catalogs: do not edit. */\n#pragma once\n#include "langpack.h"\n' +
  table('LANG_PACKS_COLOSSEUM', 'language-packs.json') + table('LANG_PACKS_XD', 'xd-language-packs.json');
fs.mkdirSync(out, { recursive: true });
const file = path.join(out, 'lang_catalog.h');
if (!fs.existsSync(file) || fs.readFileSync(file, 'utf8') !== text) fs.writeFileSync(file, text);
