(() => {
  'use strict';
  const send = message => window.chrome.webview.postMessage(message);
  const nodes = new Map();
  let retainedIds = null;
  function element(tag, className) { const e = document.createElement(tag); if (className) e.className = className; return e; }
  function isRetained(id) {
    return retainedIds === null || retainedIds.has(id);
  }
  function control(id, action, values = {}) {
    if (!isRetained(id)) return;
    send({kind:'control', id, action, ...values});
  }
  function retainControls(ids) {
    // Legacy envelopes have no ownership evidence, so they cannot retire nodes.
    if (ids === undefined) return;
    if (!Array.isArray(ids) || ids.some(id => typeof id !== 'string')) {
      throw new TypeError('retainedIds must be an array of control and tree-node IDs.');
    }
    retainedIds = new Set(ids);
    for (const [id, entry] of nodes) {
      if (retainedIds.has(id)) continue;
      nodes.delete(id);
      detachRetainedDescendants(entry.element);
      for (const cleanup of entry.cleanups) cleanup();
      entry.element.remove();
    }
  }
  function detachRetainedDescendants(element) {
    // A cached child also retains its DOM ancestors. Move only the surviving
    // subtree roots out, preserving their internal hierarchy until the next render.
    for (const child of Array.from(element.children)) {
      const entry = nodes.get(child.dataset.control);
      if (entry?.element === child && retainedIds.has(child.dataset.control)) {
        child.remove();
      } else {
        detachRetainedDescendants(child);
      }
    }
  }
  function text(e, value) { const next = String(value ?? ''); if(e.textContent !== next)e.textContent=next; }
  function value(e, next) { if(document.activeElement !== e && e.value !== String(next ?? ''))e.value=next ?? ''; }
  function appendChildren(parent, children) {
    const desired = children.map(node => render(node));
    for(let i=0;i<desired.length;i++)if(parent.children[i]!==desired[i])parent.insertBefore(desired[i],parent.children[i]||null);
    for(const child of Array.from(parent.children))if(!desired.includes(child))child.remove();
  }
  function create(n) {
    const cleanups = [];
    let e;
    switch(n.kind) {
      case 'button': e=element('button','lr-btn');e.type='button';e.addEventListener('click',()=>control(n.id,'click'));break;
      case 'label':e=element('div');break;
      case 'check':case 'radio': {
        e=element('label','control-check');const input=element('input');input.type=n.kind==='radio'?'radio':'checkbox';const span=element('span');e.append(input,span);
        input.addEventListener('change',()=>control(n.id,'check',{value:input.checked}));break;
      }
      case 'text':case 'combo':case 'number':case 'textarea': {
        e=element(n.kind==='textarea'?'textarea':'input','control-field');
        if(n.kind==='number')e.type='number';
        if (n.kind === 'combo') {
          const list = element('datalist');
          list.id = 'list-' + n.id;
          document.body.append(list);
          e.setAttribute('list', list.id);
          cleanups.push(() => list.remove());
        }
        let debounce;
        cleanups.push(() => clearTimeout(debounce));
        e.addEventListener('input',()=>{clearTimeout(debounce);debounce=setTimeout(()=>{if(n.kind==='number'){if(e.value!==''&&Number.isFinite(Number(e.value)))control(n.id,'number',{value:Number(e.value)});}else control(n.id,'text',{value:e.value});},70);});
        e.addEventListener('change',()=>{clearTimeout(debounce);if(n.kind==='number'){if(e.value!=='')control(n.id,'number',{value:Number(e.value)});}else control(n.id,'text',{value:e.value});});break;
      }
      case 'select':e=element('select','control-select');e.addEventListener('change',()=>control(n.id,'select',{value:e.selectedIndex}));break;
      case 'slider':e=element('input','control-slider');e.type='range';e.addEventListener('input',()=>control(n.id,'number',{value:Number(e.value)}));break;
      case 'table': {
        if (n.resize) {
          const table = resizableTable(n.id, n.resize);
          e = table.element;
          cleanups.push(table.dispose);
        } else {
          e = element('div', 'control-grid-table');
        }
        cleanups.push(columnSizing(n.resize ? e.firstElementChild : e, n.id));
        break;
      }
      case 'checked-list':case 'list':e=element('div','control-list');break;
      case 'source': {
        e = element('div', 'control-source');
        e.tabIndex = 0;
        e.setAttribute('role', 'region');
        e.setAttribute('aria-label', 'Raw current-level entity source');
        const spacer = element('div', 'source-spacer');
        const code = element('div', 'source-lines');
        spacer.append(code);
        e.append(spacer);
        let pending;
        cleanups.push(() => clearTimeout(pending));
        e.addEventListener('scroll', () => {
          clearTimeout(pending);
          pending = setTimeout(() => {
            const line = Math.max(0, Math.floor(e.scrollTop / 20) - 30);
            if (line < Number(e.dataset.firstLine) || line + 60 >= Number(e.dataset.lastLine)) {
              control(n.id, 'source-scroll', { document: e.dataset.document, line });
            }
          }, 50);
        });
        break;
      }
      case 'canvas': {
        e=element('div','control-canvas');const image=element('img');image.draggable=false;image.alt='Interactive research plot';e.append(image);
        const mouse=(phase,event)=>{const r=image.getBoundingClientRect();const button=phase==='up'||phase==='click'?(event.button===2?2:event.button===0?1:0):(event.buttons&2)?2:(event.buttons&1)?1:0;control(n.id,'mouse',{phase,x:(event.clientX-r.left)/Math.max(1,r.width),y:(event.clientY-r.top)/Math.max(1,r.height),button,delta:phase==='wheel'?-Math.sign(event.deltaY)*120:0});};
        image.addEventListener('pointerdown',event=>{event.preventDefault();image.setPointerCapture(event.pointerId);mouse('down',event);});
        let moved=0;image.addEventListener('pointermove',event=>{if(performance.now()-moved<32)return;moved=performance.now();mouse('move',event);});
        image.addEventListener('pointerup',event=>mouse('up',event));image.addEventListener('pointercancel',event=>mouse('up',event));image.addEventListener('click',event=>mouse('click',event));image.addEventListener('wheel',event=>{event.preventDefault();mouse('wheel',event);},{passive:false});image.addEventListener('contextmenu',event=>event.preventDefault());
        if (n.viewport) {
          e.graphViewport = window.labplusGraphViewport.attach(e, image, n.viewport, values => control(n.id, 'plot-viewport', values));
          cleanups.push(() => e.graphViewport.dispose());
        }
        break;
      }
      case 'tree':e=element('div','control-tree');break;
      case 'group':e=element('fieldset','control-group');e.append(element('legend'),element('div','control-column'));break;
      case 'tabs':e=element('div');e.append(element('div','control-tab-nav'),element('div','control-column'));break;
      default:e=element('div');break;
    }
    e.dataset.control = n.id;
    e.dataset.kind = n.kind;
    nodes.set(n.id, { element: e, cleanups });
    return e;
  }
  function render(n) {
    const e=nodes.get(n.id)?.element||create(n);e.classList.add('control-node');e.dataset.presentation=n.presentation||'';
    e.setAttribute('aria-disabled',String(!n.enabled));
    if(n.tip){e.title=n.tip;e.setAttribute('aria-description',n.tip);}else{if(n.kind!=='button')e.removeAttribute('title');e.removeAttribute('aria-description');}
    if(n.column)e.style.gridColumn=n.column+' / span '+(n.span||1);
    if(n.row)e.style.gridRow=n.row;
    if('disabled' in e)e.disabled=!n.enabled;
    switch(n.kind) {
      case 'button':
        if(n.icon==='folder'||n.icon==='trash'){
          if(e.dataset.icon!==n.icon){const icon=element('span','lr-'+n.icon+'-icon');icon.setAttribute('aria-hidden','true');e.replaceChildren(icon);}
          e.setAttribute('aria-label',n.text);e.title=n.text;
        }
        else{text(e,n.text);e.removeAttribute('aria-label');if(!n.tip)e.removeAttribute('title');}
        e.dataset.icon=n.icon||'';e.classList.toggle('lr-primary',!!n.primary);break;
      case 'label':
        if(n.collapsible){if(!e.firstChild||e.firstChild.tagName!=='DETAILS'){const details=element('details'),summary=element('summary'),body=element('div','control-caption');text(summary,'Notes and limits');details.append(summary,body);e.replaceChildren(details);}text(e.firstChild.lastChild,n.text);e.className='control-node control-notes';}
        else{text(e,n.text);e.className='control-node '+(n.heading?'control-title':n.small?'control-caption':'control-label');}break;
      case 'check':case 'radio':e.firstChild.checked=!!n.checked;e.firstChild.disabled=!n.enabled;text(e.lastChild,n.text);break;
      case 'text':case 'combo':case 'number':case 'textarea':
        value(e,n.value);e.readOnly=!!n.readonly;e.placeholder=n.placeholder||'';
        if(n.maxLength>0)e.maxLength=n.maxLength;
        if(n.kind==='number'){e.min=n.minimum;e.max=n.maximum;e.step=n.step;}
        if(n.kind!=='textarea')e.style.width=n.fill?'100%':Math.min(740,Math.max(120,n.width||180))+'px';
        if(n.kind==='textarea'){e.style.minHeight=Math.min(250,Math.max(110,n.height||110))+'px';e.wrap=n.wrap?'soft':'off';e.style.whiteSpace=n.wrap?'pre-wrap':'pre';}
        if(n.kind==='combo'){const list=document.getElementById('list-'+n.id);const signature=JSON.stringify(n.items);if(list.dataset.signature!==signature){list.replaceChildren(...n.items.map(item=>{const o=element('option');o.value=item;return o;}));list.dataset.signature=signature;}}break;
      case 'select': {
        const signature=JSON.stringify(n.items);if(e.dataset.signature!==signature){e.replaceChildren(...n.items.map(item=>{const o=element('option');text(o,item);return o;}));e.dataset.signature=signature;}
        if(document.activeElement!==e)e.selectedIndex=n.selected;break;
      }
      case 'slider':e.min=n.minimum;e.max=n.maximum;e.step=n.step||1;value(e,n.value);break;
      case 'table':renderTable(n.resize?e.firstElementChild:e,n);break;
      case 'list':case 'checked-list':renderList(e,n);e.querySelectorAll('input').forEach(input=>input.disabled=!n.enabled);break;
      case 'source': {
        const changed = e.dataset.document !== n.document;
        e.dataset.document = n.document;
        e.dataset.firstLine = n.firstLine;
        e.dataset.lastLine = n.firstLine + n.lines.length;
        e.firstChild.style.height = Math.max(1, n.totalLines) * 20 + 'px';
        const code = e.firstChild.firstChild;
        const signature = JSON.stringify([n.document, n.firstLine, n.lines, n.highlightFirst, n.highlightLast]);
        if (code.dataset.signature !== signature) {
          code.style.top = n.firstLine * 20 + 'px';
          code.replaceChildren(...n.lines.map((line, index) => {
            const row = element('div', 'source-line');
            const number = n.firstLine + index;
            row.dataset.line = number;
            row.classList.toggle('source-selected', number >= n.highlightFirst && number <= n.highlightLast);
            const gutter = element('span', 'source-number');
            text(gutter, number + 1);
            const content = element('span');
            text(content, line || ' ');
            row.append(gutter, content);
            return row;
          }));
          code.dataset.signature = signature;
        }
        if (changed || e.dataset.scrollRevision !== String(n.scrollRevision)) {
          e.dataset.scrollRevision = n.scrollRevision;
          e.scrollTop = Math.max(0, n.scrollLine - 3) * 20;
        }
        break;
      }
      case 'canvas': {
        const image = e.graphViewport?.image || e.firstChild;
        if (n.image && image.src !== n.image) image.src = n.image;
        let actions = e.querySelector(':scope > .canvas-actions');
        if (!actions) { actions = element('div', 'canvas-actions'); e.append(actions); }
        appendChildren(actions, n.actions || []);
        e.graphViewport?.update(n);
        break;
      }
      case 'tree':renderTree(e,n.nodes,!!n.checks);e.querySelectorAll('input').forEach(input=>input.disabled=!n.enabled);break;
      case 'tabs': {
        const nav=e.firstChild;
        if(nav.children.length!==n.items.length)nav.replaceChildren(...n.items.map((label,i)=>{const b=element('button');b.type='button';text(b,label);b.addEventListener('click',()=>control(n.id,'select',{value:i}));return b;}));
        Array.from(nav.children).forEach((b,i)=>b.classList.toggle('selected',i===n.selected));appendChildren(e.lastChild,n.children||[]);break;
      }
      case 'group':text(e.firstChild,n.text);appendChildren(e.lastChild,n.children||[]);break;
      default:
        e.className='control-node '+(n.kind==='toolbar'?'control-toolbar':n.kind==='grid'||n.kind==='split'?'control-grid':'control-column');
        if(n.kind==='grid')e.style.gridTemplateColumns=(n.columns||['1fr']).join(' ');
        if(n.kind==='split')e.style.gridTemplateColumns=n.vertical?`minmax(180px,${n.ratio}fr) minmax(0,${1-n.ratio}fr)`:'1fr';
        appendChildren(e,n.children||[]);break;
    }
    return e;
  }
  function resizableTable(id,{height:initialHeight,minimum,maximum}) {
    const outer=element('div','control-resizable-table'), scroller=element('div','control-grid-table'), grip=element('div','control-table-grip');
    let drag=null, currentHeight=initialHeight, savedHeight=initialHeight;
    function resize(height) {
      currentHeight=Math.min(maximum,Math.max(minimum,Math.round(height)));
      scroller.style.height=currentHeight+'px';
      grip.setAttribute('aria-valuenow',String(currentHeight));
    }
    function rememberHeight() {
      if(currentHeight===savedHeight)return;
      savedHeight=currentHeight;
      control(id,'table-height',{height:currentHeight});
    }
    scroller.addEventListener('wheel',event=>{
      const delta=event.deltaY||(event.shiftKey?event.deltaX:0);
      if(!delta||event.ctrlKey)return;
      const target=event.shiftKey?scroller:outer.closest('.lr-workspace,.research-content');
      if(!target)return;
      // Page scrolling takes precedence while there is room in that direction.
      if(!event.shiftKey&&(delta<0?target.scrollTop<=0:target.scrollTop+target.clientHeight>=target.scrollHeight-1))return;
      event.preventDefault();
      const scale=event.deltaMode===1?16:event.deltaMode===2?target.clientHeight:1;
      target.scrollTop+=delta*scale;
    },{passive:false});
    grip.tabIndex=0;grip.setAttribute('role','separator');grip.setAttribute('aria-orientation','horizontal');
    grip.setAttribute('aria-label','Resize table height');grip.title='Drag to resize the table height';
    grip.setAttribute('aria-valuemin',String(minimum));grip.setAttribute('aria-valuemax',String(maximum));
    grip.addEventListener('pointerdown',event=>{
      if(event.button!==0||drag)return;
      event.preventDefault();grip.focus({preventScroll:true});
      const pointer=event.pointerId, y=event.clientY, height=scroller.getBoundingClientRect().height;
      drag=new AbortController();
      const options={capture:true,signal:drag.signal};
      function stop() { drag.abort();drag=null;rememberHeight(); }
      window.addEventListener('pointermove',move=>{
        if(move.pointerId!==pointer)return;
        if(move.buttons&1)resize(height+move.clientY-y);else stop();
      },options);
      window.addEventListener('pointerup',up=>{
        if(up.pointerId!==pointer)return;
        resize(height+up.clientY-y);stop();
      },options);
      window.addEventListener('pointercancel',cancel=>{if(cancel.pointerId===pointer)stop();},options);
      window.addEventListener('blur',stop,options);
      try{grip.setPointerCapture(pointer);}catch(error){if(error.name!=='NotFoundError')throw error;}
    });
    grip.addEventListener('keydown',event=>{
      if(!['ArrowUp','ArrowDown','Home','End'].includes(event.key))return;
      event.preventDefault();
      resize(event.key==='Home'?minimum:event.key==='End'?maximum:currentHeight+(event.key==='ArrowDown'?24:-24));
      rememberHeight();
    });
    resize(initialHeight);
    outer.append(scroller, grip);
    return {
      element: outer,
      dispose() {
        drag?.abort();
        drag = null;
      }
    };
  }
  function applyColumnWidths(scroller, widths) {
    const table = scroller.querySelector('table');
    if (!table) return;
    table.classList.add('user-sized');
    let total = table.querySelector('.table-check-cell') ? 38 : 0;
    for (const [index, width] of widths) {
      const col = table.querySelector('col[data-column="' + index + '"]');
      if (col) col.style.width = width + 'px';
      total += width;
    }
    table.style.width = total + 'px';
  }
  function columnSizing(scroller, id) {
    let drag;
    function widths() {
      return new Map((scroller.columns || []).map(column => [column.index,
        scroller.querySelector('th[data-column="' + column.index + '"]').getBoundingClientRect().width]));
    }
    function remember(values) {
      for (const [column, width] of values) control(id, 'table-column', {column, width: Math.round(width)});
    }
    scroller.addEventListener('pointerdown', event => {
      const grip = event.target.closest('[data-resize-column]');
      if (!grip || event.button !== 0 || drag) return;
      event.preventDefault();
      grip.focus({preventScroll: true});
      const column = scroller.columns.find(column => column.index === Number(grip.dataset.resizeColumn));
      if (!column) return;
      const values = widths(), initial = values.get(column.index), pointer = event.pointerId;
      drag = new AbortController();
      scroller.columnSizing = true;
      const options = {capture: true, signal: drag.signal};
      function move(x) {
        const width = Math.min(2000, Math.max(column.minimum, Math.round(initial + x - event.clientX)));
        values.set(column.index, width);
        grip.setAttribute('aria-valuenow', String(width));
        applyColumnWidths(scroller, values);
      }
      function stop() {
        drag.abort(); drag = null; scroller.columnSizing = false;
        remember(values);
      }
      window.addEventListener('pointermove', next => {
        if (next.pointerId !== pointer) return;
        if (next.buttons & 1) move(next.clientX); else stop();
      }, options);
      window.addEventListener('pointerup', next => {
        if (next.pointerId === pointer) { move(next.clientX); stop(); }
      }, options);
      window.addEventListener('pointercancel', next => { if (next.pointerId === pointer) stop(); }, options);
      window.addEventListener('blur', stop, options);
      try { grip.setPointerCapture(pointer); } catch (error) { if (error.name !== 'NotFoundError') throw error; }
    });
    scroller.addEventListener('keydown', event => {
      const grip = event.target.closest('[data-resize-column]');
      if (!grip || !['ArrowLeft', 'ArrowRight', 'Home'].includes(event.key)) return;
      event.preventDefault(); event.stopPropagation();
      const column = scroller.columns.find(column => column.index === Number(grip.dataset.resizeColumn));
      const values = widths();
      values.set(column.index, event.key === 'Home' ? column.minimum
        : Math.min(2000, Math.max(column.minimum, values.get(column.index) + (event.key === 'ArrowRight' ? 16 : -16))));
      applyColumnWidths(scroller, values); remember(values);
    });
    return () => { drag?.abort(); drag = null; };
  }
  function renderTable(e,n) {
    function selection(){
      Array.from(e.querySelectorAll('tbody tr[data-row]')).forEach((tr,i)=>{tr.classList.toggle('selected',!!n.rows[i]?.selected);const check=tr.querySelector('input[type=checkbox]');if(check){check.checked=!!n.rows[i]?.selected;check.disabled=!n.enabled;}});
      const all=e.querySelector('thead input');if(all){all.checked=n.total>0&&n.selectionCount===n.total;all.indeterminate=n.selectionCount>0&&!all.checked;all.disabled=!n.enabled||!n.total;}
      e.querySelectorAll('thead [data-sort-column]').forEach(button=>{button.disabled=!n.enabled;});
    }
    if (e.columnSizing) { selection(); return; }
    e.columns = n.columns;
    const signature=JSON.stringify([n.columns,n.checks,n.rows.map(row=>[row.index,row.values,row.subtitle,row.note,row.unavailable]),n.total,n.empty]);
    if(e.dataset.signature===signature){selection();return;}
    const top=e.scrollTop,left=e.scrollLeft;const table=element('table'),head=element('thead'),hr=element('tr'),body=element('tbody');
    const colgroup = element('colgroup');
    if (n.checks) { const col = element('col'); col.style.width = '38px'; colgroup.append(col); }
    if(n.checks){const th=element('th','table-check-cell'),check=element('input');check.type='checkbox';check.setAttribute('aria-label','Select all checkpoints');check.addEventListener('change',()=>control(n.id,'rows-all'));th.append(check);hr.append(th);}
    n.columns.forEach(c=>{
      const col = element('col'); col.dataset.column = c.index; colgroup.append(col);
      const th=element('th');th.scope='col';th.dataset.column=c.index;th.title=c.text;
      if(c.sortable){
        const button=element('button','table-sort');button.type='button';button.dataset.sortColumn=c.index;text(button,c.text);
        button.title=c.sort==='descending'?'Return to manual order':('Sort '+c.text+(c.sort==='ascending'?' descending':' ascending'));
        if(c.sort!=='none')th.setAttribute('aria-sort',c.sort);
        button.addEventListener('click',()=>control(n.id,'sort',{column:c.index}));th.append(button);
      }else text(th,c.text);
      const grip = element('span', 'table-column-grip');
      grip.tabIndex = 0; grip.dataset.resizeColumn = c.index;
      grip.setAttribute('role', 'separator'); grip.setAttribute('aria-orientation', 'vertical');
      grip.setAttribute('aria-label', 'Resize ' + c.text + ' column');
      grip.setAttribute('aria-valuemin', String(c.minimum)); grip.setAttribute('aria-valuemax', '2000');
      grip.setAttribute('aria-valuenow', String(c.width || 100));
      grip.title = 'Drag to resize column; arrow keys adjust width';
      th.append(grip); hr.append(th);
    });head.append(hr);table.append(colgroup,head,body);
    n.rows.forEach(row=>{
      const tr=element('tr');tr.tabIndex=0;tr.dataset.row=row.index;tr.classList.toggle('unavailable',!!row.unavailable);
      tr.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();control(n.id,'row-double',{row:row.index,column:n.columns[0].index});}else if(event.key==='ArrowDown'||event.key==='ArrowUp'){const next=event.key==='ArrowDown'?tr.nextElementSibling:tr.previousElementSibling;if(next){event.preventDefault();next.focus();control(n.id,'row',{row:Number(next.dataset.row),column:n.columns[0].index,ctrl:event.ctrlKey||event.metaKey,shift:event.shiftKey});}}});
      if(n.checks){const td=element('td','table-check-cell'),check=element('input');check.type='checkbox';check.setAttribute('aria-label','Select '+row.values[0]);check.addEventListener('change',()=>control(n.id,'row-check',{row:row.index}));td.append(check);tr.append(td);}
      row.values.forEach((cell,i)=>{const td=element('td');text(td,cell);td.title=String(cell);if(i===0&&row.subtitle){const small=element('small','table-subtitle');text(small,row.subtitle);td.append(small);}if(i===1&&row.note){const small=element('small','table-subtitle');text(small,row.note);td.append(small);}td.addEventListener('click',event=>control(n.id,'row',{row:row.index,column:n.columns[i].index,ctrl:event.ctrlKey||event.metaKey,shift:event.shiftKey}));td.addEventListener('dblclick',()=>control(n.id,'row-double',{row:row.index,column:n.columns[i].index}));tr.append(td);});body.append(tr);
    });
    if(!n.rows.length){const row=element('tr','empty-row'),cell=element('td');cell.colSpan=Math.max(1,n.columns.length)+(n.checks?1:0);text(cell,n.empty);row.append(cell);body.append(row);}
    const activeSort=e.contains(document.activeElement)?document.activeElement.dataset.sortColumn:undefined;
    const activeResize=e.contains(document.activeElement)?document.activeElement.dataset.resizeColumn:undefined;
    e.replaceChildren(table);
    if (n.columns.some(column => column.width)) {
      const values = new Map(n.columns.map(column => [column.index, column.width || 100]));
      applyColumnWidths(e, values);
    }
    if(activeSort!==undefined) e.querySelector('[data-sort-column="'+activeSort+'"]')?.focus({preventScroll:true});
    if(activeResize!==undefined) e.querySelector('[data-resize-column="'+activeResize+'"]')?.focus({preventScroll:true});
    if(n.total>n.rows.length){const more=element('button','lr-btn');more.type='button';text(more,`Show more (${n.rows.length} of ${n.total})`);more.addEventListener('click',()=>control(n.id,'more'));e.append(more);}
    e.dataset.signature=signature;selection();e.scrollTop=top;e.scrollLeft=left;
  }
  function renderList(e,n) {
    const signature=JSON.stringify([n.items,n.checks,n.selected]);if(e.dataset.signature===signature)return;const scroll=e.scrollTop;
    e.replaceChildren(...n.items.map((item,index)=>{const row=element('div','control-list-row');row.classList.toggle('selected',index===n.selected);row.addEventListener('click',()=>control(n.id,'select',{value:index}));
      if(n.kind==='checked-list'){const label=element('label','control-check'),input=element('input');input.type='checkbox';input.checked=!!n.checks[index];input.disabled=!n.enabled;input.addEventListener('change',()=>control(n.id,'item-check',{index,value:input.checked}));label.append(input,document.createTextNode(item));row.append(label);}else text(row,item);return row;}));
    if(!n.items.length){const empty=element('div','control-caption');empty.style.padding='15px';text(empty,'No entries yet.');e.append(empty);}e.dataset.signature=signature;e.scrollTop=scroll;
  }
  function renderTree(parent,list,checks) {
    const signature=JSON.stringify(list);if(parent.dataset.signature===signature)return;const top=parent.scrollTop;
    function branch(n){const wrap=element('div'),row=element('div','tree-row'),expand=element('button');expand.type='button';expand.setAttribute('aria-label',n.expanded?'Collapse':'Expand');expand.disabled=!n.hasChildren;text(expand,n.hasChildren?(n.expanded?'-':'+'):'');expand.addEventListener('click',()=>control(n.id,'expand'));row.append(expand);
      if(checks){const label=element('label','control-check'),input=element('input');input.type='checkbox';input.checked=n.check;input.addEventListener('change',()=>control(n.id,'check',{value:input.checked}));label.append(input,document.createTextNode(n.text));row.append(label);}else{const label=element('span');text(label,n.text);row.append(label);row.addEventListener('click',()=>control(n.id,'select'));}
      wrap.append(row);if(n.expanded){const children=element('div','tree-children');n.nodes.forEach(child=>children.append(branch(child)));wrap.append(children);}return wrap;}
    parent.replaceChildren(...list.map(branch));parent.dataset.signature=signature;parent.scrollTop=top;
  }
  function renderControls(root,tree){appendChildren(root,tree||[]);}
  function wireWindow(){
    document.querySelectorAll('[data-window]').forEach(button=>button.addEventListener('click',()=>send({kind:'window',action:button.dataset.window})));
    ['n','s','e','w','nw','ne','sw','se'].forEach(edge=>{
      const zone=element('div','resize-zone resize-'+edge);zone.setAttribute('aria-hidden','true');document.body.append(zone);let sizing=false;
      const resize=(phase,event)=>send({kind:'resize',phase,edge,x:event.screenX,y:event.screenY});
      zone.addEventListener('pointerdown',event=>{if(event.button!==0)return;event.preventDefault();sizing=true;zone.setPointerCapture(event.pointerId);resize('start',event);});
      zone.addEventListener('pointermove',event=>{if(sizing)resize('move',event);});
      const end=event=>{if(sizing){sizing=false;resize('end',event);}};zone.addEventListener('pointerup',end);zone.addEventListener('pointercancel',end);
    });
    document.addEventListener('keydown',event=>{
      const input=event.target.closest('input[data-control]');
      const dialog=document.querySelector('.dialog-window');
      if(event.key==='Escape'||(event.ctrlKey&&event.key.toLowerCase()==='s')||(event.key==='Enter'&&(input||dialog)&&!event.target.closest('button'))){
        if (input && !isRetained(input.dataset.control)) return;
        event.preventDefault();if(input)input.dispatchEvent(new Event('change',{bubbles:true}));
        send({kind:'key',id:input?.dataset.control||'',key:event.key,ctrl:event.ctrlKey});
      }
    });
  }
  async function ready(){const emblem=new Image();emblem.src=new URL('../labplus.png',location.href).href;await Promise.all([document.fonts.ready,emblem.decode()]);send({kind:'ready'});}
  function focusContent(){const main=document.querySelector('.research-content,.lr-content')||document.body;main.tabIndex=-1;main.focus({preventScroll:true});}
  let firstFrame;
  function rendered(){
    firstFrame||=(async()=>{focusContent();await document.fonts.ready;await Promise.all([...document.images].map(image=>image.decode()));document.documentElement.getBoundingClientRect();})();
    firstFrame.then(()=>send({kind:'rendered'}));
  }
  globalThis.WorkspaceUI={send,element,text,renderControls,retainControls,wireWindow,ready,rendered,focusContent};
})();
