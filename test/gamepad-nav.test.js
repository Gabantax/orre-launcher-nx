'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const { heldInputs, nintendoLetters, scrollAxis, createRestGate, createRepeater, nextInDirection } = require('../src/gamepad-nav');

function pad({ buttons = [], axes = [0, 0, 0, 0], connected = true, mapping = 'standard', index = 0, id = 'Xbox 360 Controller (XInput STANDARD GAMEPAD)' } = {}) {
  return { connected, mapping, index, id, axes, buttons: Array.from({ length: 17 }, (_, index) => ({ pressed: buttons.includes(index), value: buttons.includes(index) ? 1 : 0 })) };
}
const rect = (left, top, width, height) => ({ left, top, right: left + width, bottom: top + height });

test('standard mapping buttons and the left stick become navigation inputs', () => {
  assert.deepEqual([...heldInputs([pad({ buttons: [0, 13] })])].sort(), ['confirm', 'down']);
  assert.deepEqual([...heldInputs([null, pad({ buttons: [1, 9] })])].sort(), ['back', 'menu']);
  assert.deepEqual([...heldInputs([pad({ axes: [-0.9, 0.2] })])], ['left']);
  // A diagonal stick moves along its stronger axis only.
  assert.deepEqual([...heldInputs([pad({ axes: [0.6, 0.7] })])], ['down']);
  assert.deepEqual([...heldInputs([pad({ axes: [0.3, -0.3] })])], []);
  assert.deepEqual([...heldInputs([pad({ buttons: [0], connected: false })])], []);
});

test('a controller printed like Nintendo\'s confirms with its A, the right-hand button', () => {
  const nintendo = () => true;
  assert.deepEqual([...heldInputs([pad({ buttons: [1] })], 0.5, nintendo)], ['confirm']);
  assert.deepEqual([...heldInputs([pad({ buttons: [0] })], 0.5, nintendo)], ['back']);
  assert.deepEqual([...heldInputs([pad({ buttons: [3, 9] })], 0.5, nintendo)].sort(), ['alternate', 'menu']);
});

test('right stick scrolls with a deadzone', () => {
  assert.equal(scrollAxis([pad({ axes: [0, 0, 0, 0.1] })]), 0);
  assert.equal(scrollAxis([pad({ axes: [0, 0, 0, -0.8] }), pad({ axes: [0, 0, 0, 0.4] })]), -0.8);
});

// Mayflash's GameCube adapter in PC mode: four controllers Chromium knows no layout for, so their axes come as the
// device lists them (main stick X and Y, C-stick, L and R triggers). Its triggers rest at -1, and an empty port can
// read held too.
const mayflash = (index, axes, buttons = []) =>
  pad({ index, id: 'MAYFLASH GameCube Controller Adapter (Vendor: 0079 Product: 1846)', mapping: '', axes, buttons });

test('the right stick scrolls only on a controller in the standard layout', () => {
  assert.equal(scrollAxis([mayflash(0, [0, 0, 0, -1, -1, 0])]), 0);
  assert.equal(scrollAxis([mayflash(0, [0, 0, 0, -1, -1, 0]), pad({ index: 1, axes: [0, 0, 0, 0.6] })]), 0.6);
});

test('an axis that has not moved since the controller appeared does nothing', () => {
  const gate = createRestGate();
  // An empty port reading its stick hard up-left and a trigger at rest, on a standard pad's right stick Y too.
  const idle = (stick = 0) => [mayflash(0, [-1, -1, 0, -1, -1, 0]), mayflash(1, [0.02, -0.01, 0, -1, -1, 0]),
    pad({ index: 2, axes: [0, 0, 0, -1] }), mayflash(3, [0, stick, 0, -1, -1, 0])];
  for (let frame = 0; frame < 120; frame++) {
    const pads = gate(idle());
    assert.deepEqual([...heldInputs(pads)], []);
    assert.equal(scrollAxis(pads), 0);
  }
  // A stick pushed on another port still moves focus.
  assert.deepEqual([...heldInputs(gate(idle(0.9)))], ['down']);
});

test('the stick that wakes a controller counts once it moves on or is let go', () => {
  const gate = createRestGate();
  // Chromium shows the controller only once it is used, so the first look already has the stick pushed.
  assert.deepEqual([...heldInputs(gate([pad({ axes: [0, 0.6, 0, 0] })]))], []);
  assert.deepEqual([...heldInputs(gate([pad({ axes: [0, 1, 0, 0] })]))], ['down']);
  const again = createRestGate();
  assert.deepEqual([...heldInputs(again([pad({ axes: [0, -1, 0, 0] })]))], []);
  assert.deepEqual([...heldInputs(again([pad({ axes: [0, 0, 0, 0] })]))], []);
  assert.deepEqual([...heldInputs(again([pad({ axes: [0, -1, 0, 0] })]))], ['up']);
  // Buttons are not held back: the press that wakes a controller still works.
  assert.deepEqual([...heldInputs(createRestGate()([pad({ buttons: [0] })]))], ['confirm']);
});

test('a controller plugged in again is looked at afresh', () => {
  const gate = createRestGate();
  gate([pad({ axes: [0, 0, 0, 0] })]);
  assert.deepEqual([...heldInputs(gate([pad({ axes: [0, -1, 0, 0] })]))], ['up']);
  gate([null]);
  assert.deepEqual([...heldInputs(gate([pad({ axes: [0, -1, 0, 0] })]))], []);
});

test('buttons fire once per press and directions repeat while held', () => {
  const update = createRepeater({ delay: 300, interval: 100 });
  assert.deepEqual(update(new Set(['confirm', 'down']), 0), ['confirm', 'down']);
  assert.deepEqual(update(new Set(['confirm', 'down']), 200), []);
  assert.deepEqual(update(new Set(['confirm', 'down']), 300), ['down']);
  assert.deepEqual(update(new Set(['confirm', 'down']), 350), []);
  assert.deepEqual(update(new Set(['confirm', 'down']), 400), ['down']);
  assert.deepEqual(update(new Set(), 410), []);
  assert.deepEqual(update(new Set(['confirm']), 420), ['confirm']);
});

test('inputs held while quiet stay silent until released', () => {
  const update = createRepeater({ delay: 300, interval: 100 });
  assert.deepEqual(update(new Set(['confirm', 'up']), 0, true), []);
  assert.deepEqual(update(new Set(['confirm', 'up']), 1000), []);
  assert.deepEqual(update(new Set(['up']), 1100), []);
  assert.deepEqual(update(new Set(['confirm']), 1200), ['confirm']);
});

test('focus moves to the nearest aligned control in the pressed direction', () => {
  // Play button with the settings cog to its right and window controls above.
  const play = rect(100, 500, 400, 72), cog = rect(510, 500, 72, 72);
  const minimize = rect(800, 10, 37, 32), close = rect(882, 10, 37, 32);
  const all = [play, cog, minimize, close];
  assert.equal(nextInDirection(play, all, 'right'), 1);
  assert.equal(nextInDirection(cog, all, 'left'), 0);
  assert.equal(nextInDirection(play, all, 'down'), -1);
  assert.equal(nextInDirection(play, all, 'up'), 2);
  assert.equal(nextInDirection(close, all, 'down'), 1);
});

test('controls side by side in a row are not above or below each other', () => {
  // A row of three settings, then a full-width row and a two-column grid below it.
  const format = rect(0, 0, 200, 62), frameRate = rect(212, 0, 200, 62), eclipse = rect(424, 0, 260, 62);
  const files = rect(0, 90, 684, 50), arch = rect(0, 170, 330, 53), fullscreen = rect(354, 170, 330, 50);
  const all = [format, frameRate, eclipse, files, arch, fullscreen];
  assert.equal(nextInDirection(format, all, 'up'), -1);
  assert.equal(nextInDirection(format, all, 'right'), 1);
  assert.equal(nextInDirection(eclipse, all, 'down'), 3);
  assert.equal(nextInDirection(fullscreen, all, 'up'), 3);
  assert.equal(nextInDirection(fullscreen, all, 'left'), 4);
  // Prefer the aligned column over a nearer diagonal one.
  assert.equal(nextInDirection(rect(354, 250, 330, 50), [arch, fullscreen], 'up'), 1);
});

test('moving down from a full-width control picks the first control in the next row', () => {
  const channel = rect(0, 0, 340, 40), update = rect(0, 60, 100, 34), removable = rect(110, 60, 140, 34);
  assert.equal(nextInDirection(channel, [update, removable], 'down'), 0);
});

test('nothing far off to the side counts as being in that direction', () => {
  // A switch at the right edge of a dialog, with the close button far above it.
  const fullscreen = rect(554, 510, 342, 60), close = rect(897, 81, 34, 34), mode = rect(554, 580, 342, 50);
  assert.equal(nextInDirection(fullscreen, [close, mode], 'right'), -1);
  assert.equal(nextInDirection(fullscreen, [close, mode], 'down'), 1);
  // A slightly lower neighbour still counts.
  assert.equal(nextInDirection(rect(0, 0, 100, 30), [rect(130, 40, 100, 30)], 'right'), 0);
});

test('only fields that take typing count as typed', () => {
  const { typed } = require('../src/gamepad-nav');
  assert.equal(typed({ tagName: 'INPUT', type: 'search' }), true);
  assert.equal(typed({ tagName: 'INPUT', type: 'text' }), true);
  assert.equal(typed({ tagName: 'TEXTAREA' }), true);
  for (const type of ['checkbox', 'range', 'radio', 'button']) assert.equal(typed({ tagName: 'INPUT', type }), false);
  assert.equal(typed({ tagName: 'SELECT' }), false);
  assert.equal(typed(null), false);
});

// A small stand-in page: elements that focus and blur, a document that hears focusin, and one controller.
function fakePage({ pads } = {}) {
  const listeners = {};
  const document = {
    activeElement: null,
    body: { querySelectorAll: () => document.elements, classList: { set: new Set(), toggle(name, on) { if (on) this.set.add(name); else this.set.delete(name); }, contains(name) { return this.set.has(name); } } },
    addEventListener(type, fn) { (listeners[type] ||= []).push(fn); },
    querySelectorAll: () => [],
    hasFocus: () => true,
    elements: []
  };
  function element(tagName, type, box) {
    const own = {}, attributes = {};
    const el = {
      tagName, type, readOnly: false, disabled: false, dataset: {}, isConnected: true,
      getAttribute: name => attributes[name] ?? null,
      setAttribute(name, value) { attributes[name] = String(value); },
      addEventListener(event, fn, options) { (own[event] ||= []).push({ fn, once: options?.once }); },
      dispatch(event, detail) { const list = own[event] || []; own[event] = list.filter(entry => !entry.once); for (const entry of list) entry.fn(detail); },
      dispatchEvent(event) { el.dispatch(event.type, event); return !event.defaultPrevented; },
      focus() {
        if (document.activeElement === el) return;
        document.activeElement?.blur();
        document.activeElement = el;
        for (const fn of listeners.focusin || []) fn({ target: el });
      },
      blur() { if (document.activeElement !== el) return; document.activeElement = null; el.dispatch('blur'); },
      click() { el.clicked = (el.clicked || 0) + 1; },
      closest: () => null, checkVisibility: () => true, scrollIntoView() {}, getBoundingClientRect: () => box
    };
    document.elements.push(el);
    return el;
  }
  let buttons = [];
  let frame = null;
  const window = {
    navigator: { getGamepads: () => pads ? pads() : [pad({ buttons })] },
    requestAnimationFrame(fn) { frame = fn; return 1; },
    addEventListener() {},
    getComputedStyle: () => ({ overflowY: 'visible' }),
    Event: class { constructor(type) { this.type = type; } },
    KeyboardEvent: class { constructor(type, init) { Object.assign(this, init, { type }); } preventDefault() { this.defaultPrevented = true; } }
  };
  let now = 0;
  // Each press is held for one frame and released for the next.
  function press(index) {
    for (const held of [[index], []]) { buttons = held; now += 500; const run = frame; frame = null; run(now); }
  }
  const fire = (type, event) => { for (const fn of listeners[type] || []) fn(event); };
  // Runs frames 16 ms apart with whatever the controllers read.
  function frames(count) { for (let i = 0; i < count && frame; i++) { now += 16; const run = frame; frame = null; run(now); } }
  return { document, window, element, press, fire, frames };
}

test('a text field the controller reaches is read-only until A picks it', () => {
  const { start } = require('../src/gamepad-nav');
  const page = fakePage();
  const button = page.element('BUTTON', 'submit', rect(0, 0, 100, 40));
  const search = page.element('INPUT', 'search', rect(0, 100, 100, 40));
  start({ document: page.document, window: page.window, defaultFocus: () => [button] });
  page.press(13); // down: the first press focuses the default control
  assert.equal(page.document.activeElement, button);
  page.press(13); // down to the search field
  assert.equal(page.document.activeElement, search);
  assert.equal(search.readOnly, true);
  page.press(0); // A: now it takes typing
  assert.equal(page.document.activeElement, search);
  assert.equal(search.readOnly, false);
  page.press(12); // the d-pad stays in a field being typed in (Steam's on-screen keyboard is chosen from with it)
  assert.equal(page.document.activeElement, search);
  page.press(1); // B stops typing, and the field is read-only again
  assert.equal(page.document.activeElement, search);
  assert.equal(search.readOnly, true);
  page.press(12); // up and away, then back: read-only again
  assert.equal(page.document.activeElement, button);
  assert.equal(search.readOnly, false);
  page.press(13);
  assert.equal(search.readOnly, true);
  // A page focusing its own field after a controller press holds it too; a touch frees it.
  page.press(12);
  search.focus();
  assert.equal(search.readOnly, true);
  page.fire('pointerdown', { target: search });
  assert.equal(search.readOnly, false);
  assert.equal(page.document.body.classList.contains('gamepad-active'), false);
});

test('while typing, controller buttons and right-stick scroll stay locked out until B', () => {
  const { start } = require('../src/gamepad-nav');
  let buttons = [], axes = [0, 0, 0, 0];
  const page = fakePage({ pads: () => [pad({ buttons, axes })] });
  const button = page.element('BUTTON', 'submit', rect(0, 0, 100, 40));
  const search = page.element('INPUT', 'search', rect(0, 100, 100, 40));
  const container = { scrollHeight: 2000, clientHeight: 500, scrollTop: 100, parentElement: null };
  search.parentElement = container;
  page.window.getComputedStyle = element => ({ overflowY: element === container ? 'auto' : 'visible' });
  const fired = [];
  const actions = Object.fromEntries(['previous', 'next', 'alternate', 'view', 'menu', 'back'].map(name => [name, () => fired.push(name)]));
  start({ document: page.document, window: page.window, defaultFocus: () => [button], actions });
  const tap = index => {
    buttons = [index]; page.frames(1);
    buttons = []; page.frames(1);
  };
  tap(13); // down: focus default button
  tap(13); // down: focus search (read-only)
  tap(0);  // A: enter typing mode
  assert.equal(page.document.activeElement, search);
  assert.equal(search.readOnly, false);
  // Buttons used by Steam's on-screen keyboard (A, X, LB, RB, Select, Start, d-pad) must not click or fire actions.
  for (const index of [0, 2, 4, 5, 8, 9, 12, 13, 14, 15]) tap(index);
  axes = [0, 0, 0, 0.9];
  page.frames(5);
  axes = [0, 0, 0, 0];
  assert.equal(page.document.activeElement, search);
  assert.equal(search.clicked || 0, 0);
  assert.deepEqual(fired, []);
  assert.equal(container.scrollTop, 100);
  // B leaves typing mode without triggering the launcher's back action; after that, actions and scrolling work again.
  tap(1);
  assert.equal(search.readOnly, true);
  assert.deepEqual(fired, []);
  tap(5);
  assert.deepEqual(fired, ['next']);
  axes = [0, 0, 0, 0.9];
  page.frames(5);
  assert.ok(container.scrollTop > 100);
});

// A team builder move field: a combobox whose list opens on Down, steps with Up and Down, picks with Enter (leaving
// the field, as src/team-builder.js does) and closes on Escape.
function moveField(page, box, moves) {
  const input = page.element('INPUT', 'text', box);
  input.setAttribute('role', 'combobox');
  input.setAttribute('aria-expanded', 'false');
  input.value = '';
  let active = null;
  input.addEventListener('keydown', event => {
    if (active === null) {
      if (event.key === 'ArrowDown') { event.preventDefault(); active = 0; input.setAttribute('aria-expanded', 'true'); }
      return;
    }
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') active = Math.max(0, Math.min(moves.length - 1, active + (event.key === 'ArrowDown' ? 1 : -1)));
    else if (event.key === 'Enter') { input.value = moves[active]; active = null; input.setAttribute('aria-expanded', 'false'); input.blur(); }
    else if (event.key === 'Escape') { active = null; input.setAttribute('aria-expanded', 'false'); }
    else return;
    event.preventDefault();
  });
  return { input, active: () => active };
}

test('A opens a move field\'s list and the d-pad moves through it, instead of on to the next move', () => {
  const { start } = require('../src/gamepad-nav');
  const page = fakePage();
  const name = page.element('INPUT', 'text', rect(0, 0, 300, 40));
  const first = moveField(page, rect(0, 100, 300, 40), ['Tackle', 'Ember', 'Flamethrower']);
  const second = moveField(page, rect(0, 160, 300, 40), ['Tackle', 'Ember']);
  let back = 0;
  start({ document: page.document, window: page.window, defaultFocus: () => [name], actions: { back: () => back++ } });
  page.press(13);
  page.press(13); // down to Move 1: passing over it opens nothing
  assert.equal(page.document.activeElement, first.input);
  assert.equal(first.input.getAttribute('aria-expanded'), 'false');
  page.press(0); // A opens its list, and the field stays read-only, so no on-screen keyboard opens
  assert.equal(first.input.getAttribute('aria-expanded'), 'true');
  assert.equal(first.input.readOnly, true);
  page.press(13);
  page.press(13);
  page.press(12); // down, down, up: through the list, still on Move 1
  assert.equal(page.document.activeElement, first.input);
  assert.equal(first.active(), 1);
  page.press(0); // A picks, and focus comes back to the field
  assert.equal(first.input.value, 'Ember');
  assert.equal(first.input.getAttribute('aria-expanded'), 'false');
  assert.equal(page.document.activeElement, first.input);
  assert.equal(first.input.readOnly, true);
  page.press(13); // and the d-pad moves on to Move 2 again
  assert.equal(page.document.activeElement, second.input);
  page.press(0);
  page.press(1); // B closes the list, without going back out of the editor
  assert.equal(second.input.getAttribute('aria-expanded'), 'false');
  assert.equal(page.document.activeElement, second.input);
  assert.equal(back, 0);
  page.press(1); // and B again goes back as it always has
  assert.equal(back, 1);
  page.press(0);
  page.press(12); // up in the list stops at its top; left or right leave it
  assert.equal(page.document.activeElement, second.input);
  assert.equal(second.active(), 0);
});

test('X types in a move field to search its list; the d-pad stays there until B', () => {
  const { start } = require('../src/gamepad-nav');
  const page = fakePage();
  const name = page.element('INPUT', 'text', rect(0, 0, 300, 40));
  const first = moveField(page, rect(0, 100, 300, 40), ['Tackle', 'Ember']);
  start({ document: page.document, window: page.window, defaultFocus: () => [name] });
  page.press(13);
  page.press(13);
  page.press(2); // X: it takes typing
  assert.equal(page.document.activeElement, first.input);
  assert.equal(first.input.readOnly, false);
  page.press(13);
  page.press(12);
  assert.equal(page.document.activeElement, first.input);
  page.press(1); // B: read-only again, and A goes into the list
  assert.equal(first.input.readOnly, true);
  page.press(0);
  assert.equal(first.input.getAttribute('aria-expanded'), 'true');
  page.press(13);
  page.press(0);
  assert.equal(first.input.value, 'Ember');
  page.press(12); // up to the name
  assert.equal(page.document.activeElement, name);
});

test('an idle GameCube adapter leaves the Settings page where it is', () => {
  const { start } = require('../src/gamepad-nav');
  // Four ports: an idle controller whose triggers rest at -1 and whose stick wobbles a little, an empty port
  // reading zero, one reading its triggers at rest, and (later) one reading everything held.
  let wobble = 0, stuckPort = false;
  const page = fakePage({ pads: () => {
    wobble = (wobble + 1) % 3;
    return [mayflash(0, [0.01 * wobble, -0.02, 0, -1, -1, 0]), mayflash(1, [0, 0, 0, 0, 0, 0]),
      mayflash(2, [0, 0, 0, -1, -1, 0]), stuckPort ? mayflash(3, [-1, -1, -1, -1, -1, -1]) : null];
  } });
  const tab = page.element('BUTTON', 'button', rect(0, 0, 100, 40));
  const setting = page.element('SELECT', 'select-one', rect(0, 900, 300, 40));
  // The Settings page, scrolled down to a setting the player clicked.
  const settings = { scrollHeight: 3000, clientHeight: 600, scrollTop: 800, parentElement: null };
  setting.parentElement = settings;
  page.window.getComputedStyle = element => ({ overflowY: element === settings ? 'auto' : 'visible' });
  page.document.querySelectorAll = () => [];
  start({ document: page.document, window: page.window, defaultFocus: () => [tab] });
  setting.focus();
  page.frames(300);
  assert.equal(settings.scrollTop, 800);
  assert.equal(page.document.activeElement, setting);
  stuckPort = true;
  page.frames(300);
  assert.equal(page.document.activeElement, setting);
  assert.equal(settings.scrollTop, 800);
});

test("Nintendo's own controllers confirm with A, on the right; other controllers and the GameCube adapter don't swap", () => {
  const pad = (id, mapping = 'standard') => ({ id, mapping });
  assert.equal(nintendoLetters(pad('Pro Controller (STANDARD GAMEPAD Vendor: 057e Product: 2009)')), true);
  assert.equal(nintendoLetters(pad('057e-2009-Pro Controller')), true);
  assert.equal(nintendoLetters(pad('Joy-Con L+R (STANDARD GAMEPAD Vendor: 057e Product: 200e)')), true);
  assert.equal(nintendoLetters(pad('Xbox Wireless Controller (STANDARD GAMEPAD Vendor: 045e Product: 0b13)')), false);
  assert.equal(nintendoLetters(pad('DualSense Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)')), false);
  assert.equal(nintendoLetters(pad('WUP-028 (Vendor: 057e Product: 0337)', '')), false);
  assert.equal(nintendoLetters(pad('USB GamePad (STANDARD GAMEPAD Vendor: 057e Product: 0337)')), false);
  assert.equal(nintendoLetters(null), false);
});
