'use strict';

// Render from this game's disc even on a direct launch, when there is no launcher window.
// Only the two sizes used by the reels and payout table leave the local renderer.
const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const heroLook = require('./hero-look');
const hsd = require('./hsd-model');

const MODELS = { colosseum: 'pkx_boss555_a1.fsys', xd: 'pkx_mirrabo_0101.fsys' };
const BYTES = (128 * 128 + 32 * 32) * 4;

function validPixels(pixels) {
  if (!(pixels instanceof Uint8Array) || pixels.length !== BYTES) return false;
  const visible = (v, i) => i % 4 === 3 && v > 0;
  const split = 128 * 128 * 4;
  return pixels.subarray(0, split).some(visible) && pixels.subarray(split).some(visible);
}

async function render(game, model, pose) {
  const { WebContentsView } = require('electron');
  const view = new WebContentsView({ webPreferences: {
    sandbox: true, contextIsolation: true, nodeIntegration: false, preload: path.join(__dirname, 'miror-preload.js')
  } });
  const contents = view.webContents;
  let timer;
  try {
    return await new Promise((resolve, reject) => {
      timer = setTimeout(() => reject(new Error('Timed out drawing the slot symbol.')), 8000);
      contents.once('render-process-gone', () => reject(new Error('The portrait renderer stopped.')));
      contents.ipc.handleOnce('miror-model', () => ({ game, model, pose }));
      contents.ipc.once('miror-result', (_event, pixels, error) => error ? reject(new Error(error)) : resolve(pixels));
      contents.loadFile(path.join(__dirname, 'miror.html')).catch(reject);
    });
  } finally {
    clearTimeout(timer);
    if (!contents.isDestroyed()) contents.close();
  }
}

// host/gamecornerui.h reads the version and game tag followed by straight-alpha RGBA.
// Include the model in the key so switching discs or replacing a model cannot leave stale art.
async function prepareMirorIcon(rom, game, folder, log, draw = render) {
  if (!Object.hasOwn(MODELS, game)) return null;
  let temp;
  try {
    const pkx = heroLook.readFile(rom, 'Miror B.', { file: MODELS[game] }, { game });
    const tag = game === 'xd' ? 'MB1X' : 'MB1C';
    const key = crypto.createHash('sha256').update(tag).update(pkx).digest('hex').slice(0, 20);
    const file = path.join(folder, 'miror-' + game + '-' + key + '.rgba');
    if (fs.existsSync(file) && fs.statSync(file).size === BYTES + 4) {
      const cached = fs.readFileSync(file);
      if (cached.toString('latin1', 0, 4) === tag && validPixels(cached.subarray(4))) return file;
    }

    const model = hsd.parseModel(pkx);
    const clip = hsd.parseClip(pkx, heroLook.idleOf(model));
    for (const texture of model.textures) delete texture.disc;
    const pixels = await draw(game, model, clip.values.slice(0, model.joints.length * 9));
    if (!validPixels(pixels)) throw new Error('No usable portrait was rendered.');
    temp = file + '.' + process.pid + '.tmp';
    fs.writeFileSync(temp, Buffer.concat([Buffer.from(tag), pixels]));
    fs.renameSync(temp, file);
    return file;
  } catch (error) {
    if (temp) try { fs.unlinkSync(temp); } catch (_) { /* The write may not have started. */ }
    log('Using the Snagem sign on the slots. ' + error.message);
    return null;
  }
}

module.exports = { prepareMirorIcon };
