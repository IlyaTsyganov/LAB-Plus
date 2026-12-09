(() => {
  'use strict';
  const element = (tag, className) => { const node = document.createElement(tag); if (className) node.className = className; return node; };
  const text = (node, value) => { const next = String(value ?? ''); if (node.textContent !== next) node.textContent = next; };
  const reconcile = (parent, children) => {
    children.forEach((child, index) => { if (parent.children[index] !== child) parent.insertBefore(child, parent.children[index] || null); });
    [...parent.children].forEach(child => { if (!children.includes(child)) child.remove(); });
  };
  function create(send) {
    const root = element('section', 'encounter-flow');
    const toolbar = element('div', 'ef-toolbar'), mapping = element('span', 'ef-mapping'), caption = element('span', 'ef-caption');
    const followLabel = element('label'), follow = element('input'); follow.type = 'checkbox'; followLabel.append(follow, document.createTextNode('Follow observed waits'));
    const jump = element('button', 'lr-btn'); jump.type = 'button'; text(jump, 'Jump to active');
    const scriptSelect = element('select', 'control-select'); scriptSelect.setAttribute('aria-label', 'Browse authored script');
    toolbar.append(followLabel, jump, scriptSelect, caption, mapping);
    const notice = element('div', 'ef-binding-detail');
    const columns = element('div', 'ef-columns'), scripts = element('aside', 'ef-scripts');
    const scenario = element('section', 'ef-scenario'), heading = element('h3'); text(heading, 'Scenario · source order');
    const scroller = element('div', 'ef-scenario-scroll'); scroller.tabIndex = 0; scroller.setAttribute('aria-label', 'Authored scenario events');
    const rows = element('div', 'ef-rows'); scroller.append(rows);
    const pager = element('div', 'ef-pager'), previous = element('button', 'lr-btn'), next = element('button', 'lr-btn'), range = element('span');
    previous.type = next.type = 'button'; text(previous, 'Previous events'); text(next, 'Next events'); pager.append(previous, range, next);
    const note = element('p', 'ef-note'); text(note, 'Observed issuance is not completion. Earlier rows and missing observations do not prove execution.');
    const pin = element('button', 'lr-btn ef-pin'); pin.type = 'button'; pin.addEventListener('click', () => action('pin', pin.dataset.source || ''));
    const scenarioFooter = element('div', 'ef-scenario-footer'); scenarioFooter.append(pager, pin);
    scenario.append(heading, scroller, scenarioFooter);
    const right = element('aside', 'ef-right'), waitsHeading = element('h3'), waits = element('div', 'ef-waits'), maintainsHeading = element('h3'), maintains = element('div', 'ef-maintains');
    text(waitsHeading, 'Why waiting'); text(maintainsHeading, 'Maintains');
    const pinned = element('div', 'ef-pinned');
    const othersHeading = element('h3'), others = element('div', 'ef-other'); text(othersHeading, 'Other observed commands');
    const waitsSection = element('section', 'ef-activity-section'), maintainsSection = element('section', 'ef-activity-section'), othersSection = element('section', 'ef-activity-section');
    waitsSection.append(waitsHeading, waits); maintainsSection.append(maintainsHeading, maintains); othersSection.append(othersHeading, others);
    right.append(waitsSection, maintainsSection, othersSection, pinned);
    columns.append(scripts, scenario, right);
    const history = element('details', 'ef-history'), summary = element('summary'), dispatches = element('ol');
    text(summary, 'Observed dispatches since connected · issued is not completed · latest 256'); history.append(summary, note, dispatches);
    root.append(toolbar, notice, columns, history);
    let state = null, retired = false, frame = null, pendingJump = null, lastRevision = null, lastContext = '', browsePending = false;
    const rowCache = new Map(), activityCache = new Map();
    function action(operation, key = '', context = state?.context) { if (!retired && context) send(context, operation, key); }
    function browse() { if (state?.follow && !browsePending) { browsePending = true; action('browse'); } }
    follow.addEventListener('change', () => action(follow.checked ? 'follow' : 'browse'));
    jump.addEventListener('click', () => action('jump'));
    scriptSelect.addEventListener('change', () => action('script', scriptSelect.value));
    previous.addEventListener('click', () => action('previous'));
    next.addEventListener('click', () => action('next'));
    scroller.addEventListener('wheel', browse, { passive: true });
    scroller.addEventListener('touchstart', browse, { passive: true });
    scroller.addEventListener('pointerdown', event => { if (event.target === scroller) browse(); });
    scroller.addEventListener('keydown', event => { if (['PageDown', 'PageUp', 'Home', 'End', 'ArrowDown', 'ArrowUp'].includes(event.key)) browse(); });
    function applyJump() {
      if (retired || !pendingJump || !scroller.isConnected || scroller.clientHeight <= 0) return;
      const request = pendingJump;
      if (request.context !== state?.context) { pendingJump = null; return; }
      const selected = rowCache.get(request.key)?.button;
      if (selected?.isConnected) {
        const row = selected.getBoundingClientRect(), viewport = scroller.getBoundingClientRect();
        if (row.top < viewport.top) scroller.scrollTop += row.top - viewport.top;
        else if (row.bottom > viewport.bottom) scroller.scrollTop += row.bottom - viewport.bottom;
      } else scroller.scrollTop = 0;
      lastRevision = request.revision;
      pendingJump = null;
    }
    const observer = new ResizeObserver(applyJump); observer.observe(scroller);
    function queueJump() {
      if (frame !== null) cancelAnimationFrame(frame);
      frame = requestAnimationFrame(() => { frame = null; applyJump(); });
    }
    function sourceRow(row) {
      let entry = rowCache.get(row.key);
      if (!entry) {
        const button = element('button', 'ef-step'), number = element('span', 'ef-number'), body = element('span'), title = element('span', 'ef-step-title'), observation = element('span', 'ef-observation'), argumentsText = element('span', 'ef-step-arguments');
        button.type = 'button'; button.dataset.event = row.key;
        body.append(title, observation, argumentsText); button.append(number, body);
        const context = state.context;
        button.addEventListener('click', () => action('select', button.dataset.event, context));
        entry = { button, number, title, observation, argumentsText }; rowCache.set(row.key, entry);
      }
      text(entry.number, `${row.script}.${row.event}\nL${row.line}`);
      text(entry.title, row.title || row.command);
      entry.title.title = row.command;
      text(entry.observation, row.observation);
      text(entry.argumentsText, row.arguments);
      entry.button.setAttribute('aria-pressed', String(row.key === state.selected));
      entry.button.classList.toggle('ef-wait-observed', !!row.wait);
      entry.button.classList.toggle('ef-maintain-observed', !!row.maintain);
      entry.button.classList.toggle('ef-user-pinned', row.key === state.pinned);
      return entry.button;
    }
    function activity(row) {
      let entry = activityCache.get(row.key);
      if (!entry) {
        const card = element('section', 'ef-activity'), title = element('strong'), status = element('span', 'ef-activity-status'), metrics = element('dl', 'ef-metrics'), detail = element('p', 'ef-note'), link = element('button', 'ef-source-link');
        const context = state.context;
        link.type = 'button'; link.addEventListener('click', () => { if (link.dataset.source) action('locate', link.dataset.source, context); });
        card.append(title, status, metrics, detail, link); entry = { card, title, status, metrics, detail, link }; activityCache.set(row.key, entry);
      }
      text(entry.title, row.title); text(entry.status, row.status); text(entry.detail, row.detail);
      entry.card.style.setProperty('--ef-depth', String(Math.min(8, row.depth)));
      entry.card.classList.toggle('ef-child-condition', row.depth > 0);
      const signature = JSON.stringify(row.metrics);
      if (entry.metrics.dataset.signature !== signature) {
        entry.metrics.replaceChildren(...row.metrics.flatMap(metric => { const label = element('dt'), value = element('dd'); text(label, metric.label); text(value, metric.value); return [label, value]; }));
        entry.metrics.dataset.signature = signature;
      }
      const source = state.rows.find(item => item.key === row.sourceKey);
      text(entry.link, row.sourceKey ? `Origin ${row.sourceKey}${source ? ' · L' + source.line : ''}` : 'Source mapping unavailable');
      entry.link.disabled = !row.sourceKey; entry.link.dataset.source = row.sourceKey || '';
      return entry.card;
    }
    return {
      element: root,
      update(nextState) {
        state = nextState;
        root.dataset.context = state.context; root.dataset.binding = state.binding; root.dataset.follow = state.follow; root.dataset.selected = state.selected;
        if (lastContext !== state.context) { rowCache.clear(); activityCache.clear(); scriptSelect.dataset.signature = ''; lastRevision = null; pendingJump = null; scroller.scrollTop = 0; lastContext = state.context; }
        if (!state.follow) browsePending = false;
        follow.checked = state.follow; follow.disabled = jump.disabled = !state.canFollow;
        text(caption, state.binding !== 'Exact' ? 'Runtime remains visible; source is not auto-linked.' : state.follow ? 'Following observed waits · counters preserve selection' : 'Browsing source · Jump to active resumes following');
        const labels = { Exact: 'Exact observed source match', Unavailable: 'Source mapping unavailable', Mismatch: 'Source / runtime mismatch', SourceChanged: 'Source changed' };
        text(mapping, labels[state.binding] || 'Source mapping unavailable'); mapping.classList.toggle('ef-exact', state.binding === 'Exact');
        text(notice, state.bindingDetail);
        const scriptsSignature = JSON.stringify(state.scripts);
        if (scriptSelect.dataset.signature !== scriptsSignature) {
          scriptSelect.replaceChildren(...state.scripts.map(script => { const option = element('option'); option.value = script.index; text(option, `Script ${script.index} · ${script.count} events`); return option; }));
          const context = state.context;
          const buttons = state.scripts.map(script => { const button = element('button', 'ef-script'); button.type = 'button'; button.dataset.script = script.index; text(button, `Script ${script.index}\n${script.count} events`); button.addEventListener('click', () => action('script', button.dataset.script, context)); return button; });
          reconcile(scripts, buttons); scriptSelect.dataset.signature = scriptsSignature;
        }
        scriptSelect.value = String(state.script); scriptSelect.disabled = !state.scripts.length;
        scripts.querySelectorAll('button').forEach(button => button.setAttribute('aria-pressed', String(Number(button.dataset.script) === state.script)));
        const activeKeys = new Set(state.rows.map(row => row.key));
        for (const [key] of rowCache) if (!activeKeys.has(key)) rowCache.delete(key);
        reconcile(rows, state.rows.map(sourceRow));
        if (!state.rows.length) { const empty = element('p', 'ef-note'); text(empty, 'No authored scenario is available. Runtime observations remain separate.'); reconcile(rows, [empty]); }
        previous.disabled = state.first <= 0; next.disabled = state.first + state.rows.length >= state.total;
        pager.hidden = state.total <= state.windowSize;
        text(range, state.total ? `${state.first + 1}–${state.first + state.rows.length} / ${state.total}` : 'No events');
        const waitRows = state.activities.filter(row => row.kind === 'wait'), maintainRows = state.activities.filter(row => row.kind === 'maintain');
        reconcile(waits, waitRows.map(activity)); reconcile(maintains, maintainRows.map(activity));
        const otherRows = state.activities.filter(row => row.kind === 'other');
        reconcile(others, otherRows.map(activity)); othersSection.hidden = !otherRows.length;
        if (!waitRows.length) { const empty = element('p', 'ef-note'); text(empty, state.live ? 'No wait was observed. This does not prove encounter completion.' : 'Current waits unavailable; retained observations are labelled.'); reconcile(waits, [empty]); }
        if (!maintainRows.length) { const empty = element('p', 'ef-note'); text(empty, 'No maintain command was observed.'); reconcile(maintains, [empty]); }
        const activeActivities = new Set(state.activities.map(row => row.key));
        for (const [key] of activityCache) if (!activeActivities.has(key)) activityCache.delete(key);
        text(pinned, state.pinned ? `User-pinned finish check: ${state.pinned}. Manager exit is a separate state.` : 'No user-pinned finish check.');
        const selected = state.rows.find(row => row.key === state.selected);
        pin.hidden = selected?.kind !== 'BlockingWait'; pin.dataset.source = state.selected;
        text(pin, state.pinned === state.selected ? 'Unpin finish check' : 'Pin finish check');
        pin.setAttribute('aria-pressed', String(state.pinned === state.selected));
        const historySignature = JSON.stringify(state.dispatches);
        if (dispatches.dataset.signature !== historySignature) {
          dispatches.replaceChildren(...state.dispatches.map(row => { const item = element('li'); text(item, `${row.time} · ${row.sourceKey} · ${row.label}`); return item; }));
          dispatches.dataset.signature = historySignature;
        }
        history.hidden = !state.dispatches.length;
        if (lastRevision !== state.scrollRevision) { pendingJump = { context: state.context, key: state.selected, revision: state.scrollRevision }; applyJump(); if (pendingJump) queueJump(); }
      },
      dispose() { retired = true; observer.disconnect(); if (frame !== null) cancelAnimationFrame(frame); frame = null; pendingJump = null; rowCache.clear(); activityCache.clear(); }
    };
  }
  function createTriggers(send) {
    const root = element('section', 'encounter-triggers'), status = element('p', 'ef-note'), columns = element('div', 'et-columns'), list = element('div', 'et-list'), detail = element('section', 'et-detail');
    const heading = element('strong'), name = element('p'), relation = element('p', 'ef-note'), declaration = element('span', 'et-badge'), instance = element('span', 'et-badge'), geometry = element('span', 'et-badge');
    const badges = element('div', 'et-badges'); badges.append(declaration, instance, geometry);
    const actions = element('div', 'et-actions'), show = element('button', 'lr-btn'), clear = element('button', 'lr-btn'), inspect = element('button', 'lr-btn'), source = element('button', 'lr-btn');
    for (const button of [show, clear, inspect, source]) button.type = 'button';
    text(show, 'Show in world'); text(clear, 'Clear highlight'); text(inspect, 'Refresh trigger list'); text(source, 'Show declaration');
    const world = element('p', 'et-world'), note = element('p', 'ef-note'); text(note, 'Visual overlay only. This does not fire, enable or activate a trigger. The highlight is pinned independently of source browsing.');
    actions.append(show, clear, inspect, source); detail.append(heading, name, relation, badges, actions, world);
    columns.append(list, detail); root.append(status, columns, note);
    let state = null, retired = false, context = '', selected = '';
    const buttons = new Map();
    const action = operation => { if (!retired && state) send(state.context, operation, state.selected); };
    show.addEventListener('click', () => { if (!show.disabled) action('show'); });
    clear.addEventListener('click', () => { if (!clear.disabled) action('clear'); });
    inspect.addEventListener('click', () => { if (!inspect.disabled) action('inspect'); });
    source.addEventListener('click', () => { if (!source.disabled) action('source'); });
    return {
      element: root,
      update(nextState) {
        state = nextState;
        root.dataset.context = state.context;
        if (context !== state.context) { buttons.clear(); context = state.context; }
        text(status, state.status);
        const rows = state.rows.map(row => {
          let entry = buttons.get(row.key);
          if (!entry) {
            const button = element('button', 'et-row'), title = element('span'), role = element('small'); button.type = 'button';
            const requestContext = state.context, key = row.key;
            button.addEventListener('click', () => { if (!retired) send(requestContext, 'select', key); });
            button.append(title, role); entry = { button, title, role }; buttons.set(row.key, entry);
          }
          text(entry.title, row.name || row.className); text(entry.role, row.role);
          entry.button.dataset.trigger = row.key; entry.button.setAttribute('aria-pressed', String(row.key === state.selected));
          return entry.button;
        });
        reconcile(list, rows);
        const liveKeys = new Set(state.rows.map(row => row.key));
        for (const [key] of buttons) if (!liveKeys.has(key)) buttons.delete(key);
        selected = state.rows.find(row => row.key === state.selected);
        text(heading, selected ? selected.role + ' · ' + (selected.name || selected.className) : 'No verified trigger relationship');
        text(name, selected?.className || '');
        text(relation, selected ? (selected.fresh ? 'Verified live relationship · ' : 'Last observed relationship · ') + selected.referenceField : 'Source browsing remains available when runtime relationships cannot be resolved.');
        text(declaration, selected?.sourceStatus || 'Source declaration unavailable');
        text(instance, selected ? (selected.fresh ? 'Observed instance ' : 'Last observed instance ') + selected.identity : 'No live instance');
        text(geometry, selected?.geometry === 'exact' ? 'Exact volume' : selected?.geometry === 'bounds' ? 'Bounds only' : 'No drawable volume');
        show.disabled = !selected?.canShow; source.disabled = !selected?.sourceAvailable;
        clear.disabled = !state.canClear; inspect.disabled = !state.canInspect;
        text(world, state.worldStatus);
      },
      dispose() { retired = true; state = null; buttons.clear(); }
    };
  }
  window.LabEncounterFlow = { create, createTriggers };
})();
