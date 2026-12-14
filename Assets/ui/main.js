(() => {
  'use strict';

  const ui = WorkspaceUI;
  const content = document.getElementById('main-content');
  let state = null;
  let page = 'Viewer';
  let built = '';

  const toolNames = [
    ['Movement lab', 'Record and compare attempts', 'Movement lab…'],
    ['Research timeline', 'Review recorded paths', 'Research timeline & path…'],
    ['Entity links', 'Explore entity references', 'Entity links…'],
    ['Level comparison', 'Compare before and after', 'Level state: before / after…'],
    ['Active encounters', 'Inspect encounter managers', 'Active encounters…'],
    ['Finisher Visualizer', 'Glory Kill and Chainsaw zones', 'Finisher Visualizer…'],
    ['Invisible numbers', 'Enemy health and game timers', 'Invisible numbers…'],
    ['Research points', 'Keep named observations', 'Research points…']
  ];
  const projectileMode =
    '<select class="control-select lr-projectile-mode" data-setting="projectileMode" aria-label="Projectile collision mode">' +
    '<option value="shotOnly">SHOTCLIP only</option>' +
    '<option value="trimOverlap">Trim overlap</option>' +
    '<option value="allClips">All clips</option></select>';

  function buildToggle(label, key) {
    return '<label class="lr-toggle"><span>' + label + '</span>' +
      '<input type="checkbox" class="lr-switch" data-setting="' + key + '" aria-label="' + label + '"></label>';
  }

  function buildHeading(title, subtitle, master = false) {
    const masterSwitch = master
      ? '<label class="lr-master"><span id="enabled-label"></span>' +
        '<input type="checkbox" class="lr-switch" data-setting="enabled" aria-label="Enable Collision Viewer"></label>'
      : '';
    return '<div class="lr-heading-row"><div><h2 class="lr-heading">' + title + '</h2>' +
      '<p class="lr-subtitle">' + subtitle + '</p></div>' + masterSwitch + '</div>';
  }

  function buildAppearance(key) {
    return '<div class="lr-appearance"><label>Color' +
      '<input type="color" data-appearance="' + key + '" aria-label="' + key + ' line and fill color"></label>' +
      '<label>Fill opacity<input type="number" min="0" max="100" step="1" data-opacity="' + key +
      '" aria-label="' + key + ' fill opacity"><span>%</span></label></div>';
  }

  function buildGeometryRow([label, key]) {
    let extra = '';
    if (key === 'shots') {
      extra = projectileMode;
    } else if (key === 'triggers') {
      extra = '<div class="lr-trigger-actions"><button type="button" class="lr-btn" data-action="types">Types</button></div>';
    }
    return '<div class="lr-geometry-row"><div class="lr-toggle-row">' + buildToggle(label, key) +
      '</div><div class="lr-geometry-settings">' + buildAppearance(key) + extra + '</div></div>';
  }

  function buildViewer() {
    const geometry = [
      ['World collision', 'world'],
      ['Projectile collision', 'shots'],
      ['Triggers', 'triggers'],
      ['Invisible walls', 'walls']
    ].map(buildGeometryRow).join('');

    return buildHeading('Collision Viewer', 'Geometry and rendering', true) +
      '<section class="lr-gamebar lr-panel"><label class="lr-path-field">Game version' +
      '<select id="game-installation" class="control-select" data-game-installation="select" aria-label="Game version"></select></label>' +
      '<button type="button" class="lr-btn" data-action="choose" aria-label="Browse for game executable" title="Browse for game executable">' +
      '<span class="lr-folder-icon" aria-hidden="true"></span></button>' +
      '<button type="button" class="lr-btn lr-primary" data-action="launch">Launch game</button></section>' +
      '<div class="lr-viewer-grid"><section class="lr-panel"><h3 class="lr-panel-title">Geometry</h3>' + geometry +
      '<div class="lr-toggle-row">' + buildToggle('Disabled volumes', 'disabled') + '</div>' +
      '<div class="lr-toggle-row">' + buildToggle('Recent changes', 'history') + '</div></section>' +
      '<section class="lr-panel"><h3 class="lr-panel-title">Rendering</h3><div class="lr-caption">Draw style</div>' +
      '<div class="lr-segment" role="group" aria-label="Draw style">' +
      '<button type="button" data-style="Outlines">Outlines</button>' +
      '<button type="button" data-style="Filled">Filled</button></div>' +
      '<label><span class="lr-range-label"><span>View distance</span>' +
      '<output id="distance-output" contenteditable="plaintext-only" role="spinbutton" aria-label="View distance, metres" aria-valuemin="20" aria-valuemax="200"></output>' +
      '</span><input type="range" class="lr-range" data-setting="distance" min="20" max="200" step="5" aria-label="View distance in metres"></label>' +
      '<div class="lr-inspector"><div class="lr-toggle-row">' + buildToggle('Volume inspector', 'inspector') +
      '</div>' + buildAppearance('inspector') +
      '<p class="lr-small">Highlight the volume under the crosshair.<br>HUD details require compatible meathook.</p></div></section></div>';
  }

  function renderPlayerStates(slots) {
    const gallery = document.getElementById('player-states');
    const previous = gallery.cards;
    if (previous && previous.length === slots.length && slots.every((slot, index) => {
      const old = previous[index];
      return slot.slot === old.slot && slot.revision === old.revision &&
        slot.health === old.health && slot.picture === old.picture;
    })) return;
    gallery.cards = slots;
    gallery.hidden = slots.length === 0;
    content.querySelector('.lr-subtitle').textContent = gallery.hidden
      ? 'Checkpoint library' : 'Player states and checkpoints';
    document.getElementById('checkpoint-heading').hidden = gallery.hidden;
    gallery.replaceChildren();
    if (gallery.hidden) return;
    const heading = document.createElement('h3');
    heading.className = 'lr-panel-title';
    heading.textContent = 'Player states / current level';
    const note = document.createElement('p');
    note.className = 'lr-small';
    note.textContent = 'Use labplus_state_load with a number or active in game. Enemies and the level stay unchanged.';
    const grid = document.createElement('div');
    grid.className = 'player-state-grid';
    for (const slot of slots) {
      const card = document.createElement('figure');
      const caption = document.createElement('figcaption');
      caption.textContent = 'Slot ' + slot.slot + '  /  ' + slot.health + ' HP';
      if (slot.picture) {
        const image = document.createElement('img');
        image.src = slot.picture;
        image.alt = 'View saved in slot ' + slot.slot;
        const zoom = document.createElement('button');
        zoom.type = 'button';
        zoom.setAttribute('aria-label', 'Enlarge preview for slot ' + slot.slot);
        zoom.setAttribute('aria-expanded', 'false');
        zoom.addEventListener('click', () => {
          const large = card.classList.toggle('expanded');
          zoom.setAttribute('aria-expanded', String(large));
          zoom.setAttribute('aria-label', (large ? 'Shrink' : 'Enlarge') + ' preview for slot ' + slot.slot);
          zoom.scrollIntoView({block: 'nearest'});
        });
        zoom.append(image);
        card.append(zoom);
      } else {
        const fallback = document.createElement('div');
        fallback.textContent = 'Preview unavailable';
        card.append(fallback);
      }
      card.append(caption);
      grid.append(card);
    }
    gallery.append(heading, note, grid);
  }

  function buildResearch() {
    const tools = toolNames.map(([title, description, name]) =>
      '<button type="button" class="lr-tool" data-tool="' + name + '"><span>' + title +
      '<small>' + description + '</small></span><span class="tool-arrow" aria-hidden="true"></span></button>'
    ).join('');
    return buildHeading('Research', 'Movement, level observations and encounter tools') +
      '<div class="lr-tools">' + tools + '</div>';
  }

  function buildLabSwitch(label, key, extra = '') {
    return '<label class="lr-toggle"><span>' + label + extra + '</span>' +
      '<input type="checkbox" class="lr-switch" data-lab="' + key + '" aria-label="' + label + '"></label>';
  }

  function buildMeterRow([label, key, note]) {
    const description = key === 'vertical'
      ? '<label class="lr-sign-option"><input type="checkbox" data-lab="verticalShowSign" aria-label="Show vertical speed sign">Show +/− sign</label>'
      : '<div class="lr-small">' + note + '</div>';
    const fields = ['x', 'y', 'size'].map(field => {
      const minimum = field === 'size' ? '0.1' : '0';
      const maximum = field === 'size' ? '10' : '2147483647';
      const step = field === 'size' ? '0.1' : '10';
      return '<input type="number" min="' + minimum + '" max="' + maximum + '" step="' + step +
        '" data-lab="' + key + '.' + field + '" aria-label="' + label + ' ' + field + '">';
    }).join('');
    return '<div class="lr-meter-row"><div>' + label + description + '</div>' +
      '<input type="checkbox" class="lr-switch" data-lab="' + key + '.enabled" aria-label="' + label + ' speedometer">' +
      fields + '<input type="color" data-lab="' + key + '.color" aria-label="' + label + ' text color"></div>';
  }

  function buildLab() {
    const meters = [
      ['Horizontal', 'current', 'Current speed'],
      ['Landing', 'landing', 'Last horizontal impact'],
      ['Vertical', 'vertical', '']
    ].map(buildMeterRow).join('');

    return buildHeading('LAB', 'Speedometers and game options') +
      '<section class="lr-panel lr-meters"><div class="lr-meter-heading"><h3 class="lr-panel-title">Speedometers</h3>' +
      buildLabSwitch('Enabled', 'speedometersEnabled') + '</div>' +
      '<div class="lr-meter-head"><span>Speedometer</span><span>Visible</span><span>X · px</span>' +
      '<span>Y · px</span><span>Size</span><span>Color</span></div>' + meters + '</section>' +
      '<section class="lr-panel lr-lab-options"><h3 class="lr-panel-title">Game options</h3><div class="lr-lab-fixes">' +
      buildLabSwitch('Lighting Fix', 'lightingFix', '<span class="lr-small" data-feature="lighting"></span>') +
      buildLabSwitch('Q/E + Modbot fix', 'modbotFix', '<span class="lr-small" data-feature="modbot"></span>') +
      buildLabSwitch('Remove checkpoint and mission reset delay', 'removeCheckpointDelay',
        '<span class="lr-small">Remove the timed locks on Load Checkpoint and Reset Mission.</span>' +
        '<span class="lr-small" data-feature="checkpointDelay"></span>') +
      buildLabSwitch('Hide AMD driver line', 'hideDriverName',
        '<span class="lr-small">Hide CPU, GPU and AMD driver names in statistics.</span>') +
      '</div><label class="lr-tint"><span class="lr-range-label"><span>Red screen opacity</span>' +
      '<output id="tint-output">100%</output></span>' +
      '<input type="range" class="lr-range" min="0" max="100" step="1" data-lab="tintOpacity" aria-label="Red screen opacity">' +
      '<span class="lr-range-label"><span>Clear · 0%</span><span>Default · 100%</span></span></label>' +
      '</section>';
  }

  function buildOther() {
    return buildHeading('Other', 'Game installations and input') +
      '<section class="lr-panel lr-installations"><h3 class="lr-panel-title">Game installations</h3>' +
      '<p class="lr-small">Add installed versions, then choose one in Viewer. All versions share the game’s Steam saves.</p>' +
      '<div class="lr-installation-controls"><label class="lr-path-field">Installation' +
      '<select class="control-select" data-game-installation="select" aria-label="Manage game installation"></select></label>' +
      '<button type="button" class="lr-btn" data-action="choose">+ Add executable</button>' +
      '<button type="button" class="lr-btn" data-game-installation="remove">Remove</button></div>' +
      '<label class="lr-path-field">Display name<input type="text" class="control-field" maxlength="120" ' +
      'data-game-installation="rename" aria-label="Game installation display name"></label>' +
      '<p class="lr-small">Leave the name empty to use the detected game version.</p>' +
      '<p id="installation-path" class="lr-small"></p></section>' +
      '<section class="lr-panel lr-input-options"><h3 class="lr-panel-title">Input</h3>' +
      '<label class="lr-toggle"><span>Windows 11 Alt-Tab / dossier workaround' +
      '<span class="lr-small">Experimental; requires in-game verification on Windows 11.</span></span>' +
      '<input type="checkbox" class="lr-switch" data-preference="altTabDossierWorkaroundEnabled" aria-label="Windows 11 Alt-Tab / dossier workaround"></label></section>';
  }

  function renderHeader() {
    document.getElementById('app-version').textContent = state.appVersion || '';
    const gameRunning = state.gameStatus === 'Running';
    const restart = state.viewerStatus === 'Restart game' || state.viewerStatus === 'Update pending' ||
      state.labStatus === 'Restart game';
    const selectedRunning = state.labStatus === 'Restart game' || state.labStatus?.startsWith('Running ');
    document.getElementById('header-status').textContent = gameRunning
      ? (!selectedRunning ? 'Game running · selected installation not attached'
        : restart ? 'Restart game' : 'Running ' + (state.gameVersion || 'unknown'))
      : (state.launchStatus || 'Game not running');
  }

  function renderPage() {
    if (built === page) return;
    content.replaceChildren();
    content.innerHTML = page === 'Viewer' ? buildViewer()
      : page === 'Research' ? buildResearch()
      : page === 'LAB' ? buildLab()
      : page === 'Other' ? buildOther()
      : buildHeading('Saves', 'Checkpoint library') +
        '<section id="player-states" class="lr-panel" hidden></section>' +
        '<h3 id="checkpoint-heading" class="lr-panel-title" hidden>Checkpoint library</h3>' +
        '<div id="saves-controls" class="saves-content"></div>';
    built = page;

    const output = document.getElementById('distance-output');
    if (output) {
      output.addEventListener('keydown', handleDistanceKeyDown);
      output.addEventListener('blur', handleDistanceBlur);
    }
  }

  function handleDistanceKeyDown(event) {
    const output = event.currentTarget;
    if (event.key === 'Enter') {
      event.preventDefault();
      output.blur();
    } else if (event.key === 'ArrowUp' || event.key === 'ArrowDown') {
      event.preventDefault();
      ui.send({
        kind: 'setting', name: 'distance',
        value: Math.max(20, Math.min(200, state.distance + (event.key === 'ArrowUp' ? 1 : -1)))
      });
    }
  }

  function handleDistanceBlur(event) {
    const output = event.currentTarget;
    const number = parseInt(output.textContent, 10);
    if (Number.isFinite(number)) {
      ui.send({kind: 'setting', name: 'distance', value: Math.max(20, Math.min(200, number))});
    } else {
      output.textContent = state.distance + ' m';
    }
  }

  function renderNavigation() {
    document.querySelectorAll('[data-screen]').forEach(button => {
      if (button.dataset.screen === page) {
        button.setAttribute('aria-current', 'page');
      } else {
        button.removeAttribute('aria-current');
      }
    });
  }

  function applyViewerState() {
    content.querySelectorAll('[data-setting]').forEach(input => {
      const key = input.dataset.setting;
      input.disabled = (key !== 'enabled' && !state.enabled) || (key === 'projectileMode' && !state.shots);
      if (input.type === 'checkbox') {
        input.checked = !!state[key];
      } else if (document.activeElement !== input) {
        input.value = state[key];
      }
    });
    content.querySelectorAll('[data-style]').forEach(button => {
      button.disabled = !state.enabled;
      button.setAttribute('aria-pressed', String(button.dataset.style === state.style));
    });
    content.querySelectorAll('[data-appearance],[data-opacity]').forEach(input => {
      const key = input.dataset.appearance || input.dataset.opacity;
      input.disabled = !state.enabled;
      if (document.activeElement !== input) {
        input.value = input.dataset.appearance ? state.appearances[key].color : state.appearances[key].fillOpacity;
      }
    });
    const types = content.querySelector('[data-action=types]');
    if (types) types.disabled = !state.enabled;
    const enabled = document.getElementById('enabled-label');
    if (enabled) enabled.textContent = state.enabled ? 'Enabled' : 'Disabled';

    const output = document.getElementById('distance-output');
    if (output) {
      if (document.activeElement !== output) output.textContent = state.distance + ' m';
      output.contentEditable = state.enabled ? 'plaintext-only' : 'false';
      output.setAttribute('aria-disabled', String(!state.enabled));
      output.setAttribute('aria-valuenow', state.distance);
    }
    const launch = content.querySelector('[data-action=launch]');
    if (launch) launch.disabled = !state.canLaunch;
  }

  function applyGameInstallations() {
    const installations = state.gameInstallations || [];
    const selected = installations.find(item => item.id === state.selectedGameInstallationId);
    content.querySelectorAll('select[data-game-installation]').forEach(select => {
      const options = installations.map(item => [item.id, item.displayName]);
      const signature = JSON.stringify(options);
      if (select.dataset.options !== signature) {
        select.replaceChildren();
        if (!options.length) select.add(new Option('No installation added', ''));
        for (const [id, label] of options) select.add(new Option(label, id));
        select.dataset.options = signature;
      }
      select.value = state.selectedGameInstallationId || '';
      select.title = selected?.executablePath || 'Add DOOMEternalx64vk.exe to choose a game version';
      select.disabled = !state.canEditGameInstallations || !installations.length;
    });
    const name = content.querySelector('input[data-game-installation="rename"]');
    if (name) {
      if (document.activeElement !== name || name.dataset.id !== selected?.id) name.value = selected?.name || '';
      name.dataset.id = selected?.id || '';
      name.placeholder = selected?.detectedVersion || 'Unknown version';
      name.disabled = !state.canEditGameInstallations || !selected;
    }
    const path = document.getElementById('installation-path');
    if (path) path.textContent = selected?.executablePath || 'No installation added.';
    const remove = content.querySelector('[data-game-installation="remove"]');
    if (remove) remove.disabled = !state.canEditGameInstallations || !selected;
    const add = content.querySelector('[data-action="choose"]');
    if (add) add.disabled = !state.canEditGameInstallations;
    content.querySelectorAll('[data-preference]').forEach(input => {
      input.checked = !!state[input.dataset.preference];
    });
  }

  function applyLabState() {
    content.querySelectorAll('[data-lab]').forEach(input => {
      const keys = input.dataset.lab.split('.');
      const value = keys.reduce((value, key) => value?.[key], state.lab);
      if (input.type === 'checkbox') {
        input.checked = !!value;
      } else if (document.activeElement !== input) {
        input.value = value;
      }
    });
    for (const key of ['lighting', 'modbot', 'checkpointDelay']) {
      const text = content.querySelector('[data-feature=' + key + ']');
      if (text) {
        const feature = state.labFeatures?.[key];
        text.textContent = feature ? feature
          : (key === 'lighting' ? 'Waiting for game · requires NVIDIA.' : 'Waiting for game.');
      }
    }
    const tint = document.getElementById('tint-output');
    if (tint) tint.textContent = state.lab.tintOpacity + '%';
  }

  function render() {
    if (!state) return;
    renderHeader();
    renderPage();
    renderNavigation();
    applyViewerState();
    applyLabState();
    applyGameInstallations();
    if (page === 'Saves') {
      renderPlayerStates(state.playerStates || []);
      ui.renderControls(document.getElementById('saves-controls'), state.saves || []);
    }
  }

  function handleClick(event) {
    const nav = event.target.closest('[data-screen]');
    if (nav) {
      page = nav.dataset.screen;
      ui.send({kind: 'navigate', page});
      render();
      return;
    }
    const remove = event.target.closest('[data-game-installation="remove"]');
    if (remove && !remove.disabled) {
      ui.send({kind: 'game-installation', action: 'remove', id: state.selectedGameInstallationId});
    }
    const action = event.target.closest('[data-action]');
    if (action && !action.disabled) {
      if (action.dataset.action === 'launch') action.disabled = true;
      ui.send({kind: 'action', name: action.dataset.action});
    }
    const tool = event.target.closest('[data-tool]');
    if (tool) ui.send({kind: 'tool', name: tool.dataset.tool});
    const style = event.target.closest('[data-style]');
    if (style && !style.disabled) {
      ui.send({kind: 'setting', name: 'style', value: style.dataset.style});
    }
  }

  function handleInput(event) {
    const input = event.target;
    if (input.disabled) return;
    const deferSave = input.type === 'range';
    if (input.dataset.setting) {
      const value = input.type === 'checkbox' ? input.checked
        : input instanceof HTMLSelectElement ? input.value : Number(input.value);
      ui.send({kind: 'setting', name: input.dataset.setting, value, deferSave});
    }
    if (input.dataset.preference) {
      ui.send({kind: 'preference', name: input.dataset.preference, value: input.checked});
    }
    if (input.dataset.lab) {
      const value = input.type === 'checkbox' ? input.checked
        : input.type === 'color' ? input.value : Number(input.value);
      ui.send({kind: 'lab-setting', name: input.dataset.lab, value, deferSave});
    }
    if (input.dataset.opacity && input.value !== '') {
      ui.send({kind: 'appearance', name: input.dataset.opacity, opacity: Number(input.value)});
    }
  }

  function handleChange(event) {
    const input = event.target;
    if (input.dataset.gameInstallation && !input.disabled) {
      const action = input.dataset.gameInstallation;
      if (action === 'select') {
        ui.send({kind: 'game-installation', action, id: input.value});
      } else if (action === 'rename') {
        ui.send({kind: 'game-installation', action, id: input.dataset.id, name: input.value});
      }
    }
    if (input.matches('[data-window-size]')) {
      ui.send({kind: 'window-size', value: input.value});
    }
    if (input.dataset.appearance && !input.disabled) {
      ui.send({kind: 'appearance', name: input.dataset.appearance, color: input.value});
    }
  }

  function handleMessage(event) {
    if (event.data.kind === 'state') {
      ui.retainControls(event.data.retainedIds);
      state = event.data.state;
      render();
      ui.rendered();
    } else if (event.data.kind === 'error') {
      document.getElementById('feedback').textContent = event.data.text;
    }
  }

  document.addEventListener('click', handleClick);
  document.addEventListener('input', handleInput);
  document.addEventListener('change', handleChange);
  window.chrome.webview.addEventListener('message', handleMessage);
  globalThis.labplusSnapshot = () => ({page, state});
  ui.wireWindow();
  ui.ready();
})();
