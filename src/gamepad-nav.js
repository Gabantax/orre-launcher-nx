'use strict';

// Lets a game controller drive the launcher: the left stick and d-pad move
// focus to the nearest control on screen, A activates it (stepping through a
// list's choices), left and right move a slider, and the remaining buttons
// call actions supplied by the renderer. A text field with a list of choices
// (a combobox, like the team builder's moves and items) opens its list on A,
// which then takes the d-pad, and X types in it.
(function (root) {
  // Standard Gamepad mapping: https://w3c.github.io/gamepad/#remapping
  const BUTTONS = { confirm: 0, back: 1, alternate: 2, previous: 4, next: 5, view: 8, menu: 9, up: 12, down: 13, left: 14, right: 15 };
  const DIRECTIONS = ['up', 'down', 'left', 'right'];
  const FOCUSABLE = 'button, select, input:not([type="hidden"]), textarea, summary, a[href], [tabindex]:not([tabindex="-1"])';
  const TYPED = ['text', 'search', 'email', 'url', 'tel', 'password', 'number'];

  // A field that takes typing. Focus alone on one opens Steam's on-screen keyboard on a Steam Deck.
  function typed(element) {
    return Boolean(element) && (element.tagName === 'TEXTAREA' || (element.tagName === 'INPUT' && TYPED.includes(element.type || 'text')));
  }

  // A text field with a list of choices (role combobox): the arrow keys open the list and step through it, Enter
  // picks, Escape closes it, and aria-expanded says whether it's open.
  function combobox(element) {
    return typed(element) && element.getAttribute('role') === 'combobox';
  }
  function listed(element) {
    return combobox(element) && element.getAttribute('aria-expanded') === 'true';
  }

  function pressed(gamepad, index) {
    const button = gamepad.buttons[index];
    return Boolean(button && (button.pressed || button.value > 0.5));
  }

  // Nintendo's own controllers (Switch Pro, Joy-Con: vendor 057e) in the standard layout. Chromium puts their buttons
  // where an Xbox pad's are, so B (bottom) is button 0 and A (right) is button 1, and without this B confirmed. Their
  // GameCube adapter (057e, product 0337) isn't one: Chromium knows no layout for it.
  function nintendoLetters(gamepad) {
    const id = String(gamepad?.id || '');
    return gamepad?.mapping === 'standard' && /vendor: ?057e|pro controller|joy-con|nintendo switch/i.test(id) && !/product: ?0337/i.test(id);
  }

  // letters(gamepad): its A, B, X and Y are printed like Nintendo's (A on the right), so A confirms there.
  function heldInputs(gamepads, deadzone = 0.5, letters = () => false) {
    const held = new Set();
    for (const gamepad of gamepads) {
      if (!gamepad?.connected) continue;
      const swap = letters(gamepad);
      for (const [name, index] of Object.entries(BUTTONS)) if (pressed(gamepad, swap && index < 4 ? index ^ 1 : index)) held.add(name);
      // Only the stronger axis counts, so a slightly diagonal stick still moves in one direction.
      const [x = 0, y = 0] = gamepad.axes;
      if (Math.max(Math.abs(x), Math.abs(y)) < deadzone) continue;
      if (Math.abs(x) > Math.abs(y)) held.add(x < 0 ? 'left' : 'right');
      else held.add(y < 0 ? 'up' : 'down');
    }
    return held;
  }

  // Only a controller in the standard layout says which axis is its right stick. Chromium knows no layout for some,
  // such as Mayflash's GameCube adapter in PC mode, and passes on their axes as the device lists them: on a GameCube
  // adapter the fourth is a trigger (Chromium's own map for the XSkills adapter says so), which rests at -1, and it
  // scrolled the page up for as long as the adapter was plugged in.
  function scrollAxis(gamepads, deadzone = 0.25) {
    let strongest = 0;
    for (const gamepad of gamepads) {
      const y = gamepad?.connected && gamepad.mapping === 'standard' ? gamepad.axes[3] || 0 : 0;
      if (Math.abs(y) > Math.abs(strongest)) strongest = y;
    }
    return Math.abs(strongest) < deadzone ? 0 : strongest;
  }

  // Leaves out the axes of each controller that have not yet moved since the launcher first saw it, until they
  // come back to the middle or move from where they were. An idle controller doesn't always read zero: an empty
  // port on a GameCube adapter can read held, and an axis that is really a trigger rests at one end. Such an axis
  // never moves focus or the page. The stick a player pushes to wake the controller (Chromium shows controllers
  // only after one is used) counts once it moves on, or is let go. Buttons pass as they are, so the first press
  // still works; one held from the start fires once at most (createRepeater).
  function createRestGate({ centre = 0.5, moved = 0.25 } = {}) {
    const pads = new Map();
    return function gate(gamepads) {
      const present = new Set();
      const gated = gamepads.map(gamepad => {
        if (!gamepad?.connected) return gamepad;
        const key = `${gamepad.index}:${gamepad.id}`;
        present.add(key);
        let state = pads.get(key);
        if (!state) pads.set(key, state = { first: [...gamepad.axes], live: [] });
        const axes = [...gamepad.axes].map((value, index) => {
          const first = state.first[index] ?? value;
          if (Math.abs(value) < centre || Math.abs(value - first) > moved) state.live[index] = true;
          return state.live[index] ? value : 0;
        });
        return { connected: true, index: gamepad.index, id: gamepad.id, mapping: gamepad.mapping, axes, buttons: gamepad.buttons };
      });
      // A controller unplugged and plugged in again is looked at afresh.
      for (const key of pads.keys()) if (!present.has(key)) pads.delete(key);
      return gated;
    };
  }

  // Fires each input once when pressed; directions repeat while held. Inputs
  // held while quiet stay silent until released, so a button still down from
  // playing the game does nothing when the launcher gets focus back.
  function createRepeater({ delay = 380, interval = 110 } = {}) {
    const states = new Map();
    return function update(held, now, quiet = false) {
      const fired = [];
      for (const name of states.keys()) if (!held.has(name)) states.delete(name);
      for (const name of held) {
        const state = states.get(name);
        if (quiet) states.set(name, { next: Infinity });
        else if (!state) { states.set(name, { next: now + delay }); fired.push(name); }
        else if (DIRECTIONS.includes(name) && now >= state.next) { state.next = now + interval; fired.push(name); }
      }
      return fired;
    };
  }

  // Picks the rectangle to move to from `from`. Candidates must lie past the
  // current control's centre and within about 45 degrees of the direction, so
  // nothing far off to the side is picked; aligned ones are preferred over
  // closer diagonal ones.
  function nextInDirection(from, candidates, direction) {
    const vertical = direction === 'up' || direction === 'down';
    const fx = (from.left + from.right) / 2, fy = (from.top + from.bottom) / 2;
    let best = -1, bestScore = Infinity;
    candidates.forEach((to, index) => {
      const ahead = { up: to.bottom < fy, down: to.top > fy, left: to.right < fx, right: to.left > fx }[direction];
      if (!ahead) return;
      const gap = Math.max(0, { up: from.top - to.bottom, down: to.top - from.bottom, left: from.left - to.right, right: to.left - from.right }[direction]);
      const cross = vertical ? Math.max(0, to.left - from.right, from.left - to.right) : Math.max(0, to.top - from.bottom, from.top - to.bottom);
      if (cross > gap + 24) return;
      // Candidates whose centre lies alongside the current control tie, so the first in the row wins.
      const centre = vertical ? (to.left + to.right) / 2 : (to.top + to.bottom) / 2;
      const offset = vertical ? Math.max(0, from.left - centre, centre - from.right) : Math.max(0, from.top - centre, centre - from.bottom);
      const score = gap + cross * 2 + offset * 0.01;
      if (score < bestScore) { best = index; bestScore = score; }
    });
    return best;
  }

  function start({ document, window, regions = '', defaultFocus = () => [], paused = () => false, letters = nintendoLetters, actions = {} }) {
    const repeat = createRepeater();
    const gate = createRestGate();
    let frame = 0, lastFrame = 0;

    // An open menu (a popover) or dialog keeps focus inside it.
    const scope = () => [...document.querySelectorAll('[popover]:popover-open')].pop() ||
      [...document.querySelectorAll('dialog[open]')].pop() || document.body;
    // Small or hidden inputs, like switch checkboxes, navigate by their visible label.
    const region = element => (regions && element.closest(regions)) || element;
    // checkVisibility also rejects the contents of a closed <details>, which still have a layout box.
    const usable = element => !element.disabled && !element.closest('[inert]') &&
      element.checkVisibility({ visibilityProperty: true });
    const candidates = () => [...scope().querySelectorAll(FOCUSABLE)].filter(usable);
    // The field whose list A entered: the d-pad moves through the list until A picks, B closes it or focus leaves.
    let choosing = null;

    function setActive(active) { document.body.classList.toggle('gamepad-active', active); }

    // A text field the controller reaches is read-only until A picks it, so passing over one (or a page
    // focusing its search box) doesn't open Steam's on-screen keyboard. It takes typing again when A is
    // pressed on it, when it is touched or clicked, and once focus leaves it.
    function hold(element) {
      if (!typed(element) || element.readOnly || 'gamepadTyping' in element.dataset) return;
      element.readOnly = true;
      element.dataset.gamepadHeld = '';
      element.addEventListener('blur', () => release(element), { once: true });
    }
    function release(element) {
      if (choosing === element) choosing = null;
      if (!element || !('gamepadHeld' in element.dataset)) return false;
      delete element.dataset.gamepadHeld;
      element.readOnly = false;
      return true;
    }
    const active = () => document.body.classList.contains('gamepad-active');
    document.addEventListener('focusin', event => { if (active()) hold(event.target); }, true);

    document.addEventListener('pointerdown', event => { setActive(false); release(event.target); }, true);
    document.addEventListener('mousemove', event => { if (event.movementX || event.movementY) setActive(false); }, true);

    // The field's own keys, as a keyboard would press them.
    function press(element, key) {
      element.dispatchEvent(new window.KeyboardEvent('keydown', { key, bubbles: true, cancelable: true }));
    }

    // A, or X in a field with a list: the field takes typing, and Steam's on-screen keyboard opens on a Steam Deck.
    function type(element) {
      if (!release(element)) return false;
      // Focused afresh, so the on-screen keyboard sees a field to type in; typing lasts until focus leaves.
      element.blur();
      element.dataset.gamepadTyping = '';
      element.addEventListener('blur', () => delete element.dataset.gamepadTyping, { once: true });
      element.focus({ preventScroll: true });
      return true;
    }

    // In a field being typed in, the controller belongs to Steam's on-screen keyboard: directions, A, X, bumpers,
    // Start and Select are all used there, and the launcher still reads them. B stops typing and navigation resumes;
    // the field keeps what was typed.
    function typing(name, focused) {
      if (name === 'back') {
        delete focused.dataset.gamepadTyping;
        hold(focused);
      }
      return true;
    }

    // In a list A entered: up and down move through it, A picks, B closes it; left and right leave it.
    function choose(name, focused) {
      if (name === 'up' || name === 'down') press(focused, name === 'up' ? 'ArrowUp' : 'ArrowDown');
      else if (name === 'confirm' || name === 'back') {
        choosing = null;
        press(focused, name === 'confirm' ? 'Enter' : 'Escape');
        // A pick leaves the field (blur), or draws it afresh; focus comes back to it, to move on from there.
        const label = focused.getAttribute('aria-label');
        const field = focused.isConnected ? focused : label && candidates().find(element => element.getAttribute('aria-label') === label);
        if (field && document.activeElement !== field && candidates().includes(field)) focus(field);
      } else return false;
      return true;
    }

    function focus(element) {
      hold(element);
      element.focus({ preventScroll: true });
      region(element).scrollIntoView({ block: 'nearest', inline: 'nearest' });
    }

    function focusDefault(available) {
      const preferred = defaultFocus().find(element => available.includes(element)) || available[0];
      if (preferred) focus(preferred);
    }

    function cycle(select, step) {
      const options = [...select.options];
      for (let i = 1; i <= options.length; i++) {
        const index = (select.selectedIndex + step * i + options.length * i) % options.length;
        if (options[index].disabled) continue;
        if (index === select.selectedIndex) return;
        select.selectedIndex = index;
        select.dispatchEvent(new window.Event('change', { bubbles: true }));
        return;
      }
    }

    function slide(range, step) {
      const before = range.value;
      if (step > 0) range.stepUp(); else range.stepDown();
      if (range.value === before) return;
      range.dispatchEvent(new window.Event('input', { bubbles: true }));
      range.dispatchEvent(new window.Event('change', { bubbles: true }));
    }

    function scrollable(element) {
      const style = window.getComputedStyle(element);
      return element.scrollHeight > element.clientHeight + 1 && /(auto|scroll)/.test(style.overflowY);
    }

    function scroll(amount) {
      const area = scope();
      let target = document.activeElement;
      while (target && target !== area && !scrollable(target)) target = target.parentElement;
      if (!target || !scrollable(target)) target = [...area.querySelectorAll('*')].find(scrollable);
      if (target) target.scrollTop += amount;
    }

    function handle(name) {
      setActive(true);
      const available = candidates();
      const focused = available.includes(document.activeElement) ? document.activeElement : null;
      if (!focused && (DIRECTIONS.includes(name) || name === 'confirm')) return focusDefault(available);
      if (choosing && (choosing !== focused || !listed(focused))) choosing = null;
      if (choosing && choose(name, focused)) return settle();
      if (focused && 'gamepadTyping' in focused.dataset && typing(name, focused)) return settle();
      if ((name === 'left' || name === 'right') && focused.type === 'range') slide(focused, name === 'right' ? 1 : -1);
      else if (DIRECTIONS.includes(name)) {
        const others = available.filter(element => region(element) !== region(focused));
        const index = nextInDirection(region(focused).getBoundingClientRect(),
          others.map(element => region(element).getBoundingClientRect()), name);
        if (index >= 0) focus(others[index]);
      } else if (name === 'confirm') {
        if (focused.tagName === 'SELECT') cycle(focused, 1);
        // A field with a list opens it and goes into it, read-only still, so no on-screen keyboard opens.
        else if (combobox(focused) && 'gamepadHeld' in focused.dataset) {
          if (!listed(focused)) press(focused, 'ArrowDown');
          if (listed(focused)) choosing = focused;
        }
        else if (!type(focused)) focused.click();
      } else if (name === 'alternate' && focused?.tagName === 'SELECT') cycle(focused, -1);
      else if (name === 'alternate' && combobox(focused)) type(focused);
      else actions[name]?.();
      settle();
    }

    // An action that hides the focused control, like a setup step's Back, should not strand focus.
    function settle() {
      const after = candidates();
      if (!after.includes(document.activeElement)) focusDefault(after);
    }

    function loop(now) {
      frame = 0;
      const gamepads = gate([...(window.navigator.getGamepads?.() || [])]);
      if (!gamepads.some(gamepad => gamepad?.connected)) return;
      const quiet = !document.hasFocus() || paused();
      for (const name of repeat(heldInputs(gamepads, 0.5, letters), now, quiet)) handle(name);
      const typingNow = Boolean(document.activeElement && 'gamepadTyping' in document.activeElement.dataset);
      const axis = quiet || typingNow ? 0 : scrollAxis(gamepads);
      if (axis) scroll(axis * Math.min(50, now - lastFrame) * 0.9);
      lastFrame = now;
      frame = window.requestAnimationFrame(loop);
    }
    function wake() { if (!frame) frame = window.requestAnimationFrame(loop); }
    window.addEventListener('gamepadconnected', wake);
    wake();
  }

  const api = { heldInputs, nintendoLetters, scrollAxis, createRestGate, createRepeater, nextInDirection, typed, combobox, listed, start };
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.coloGamepadNav = api;
})(typeof globalThis === 'object' ? globalThis : this);
