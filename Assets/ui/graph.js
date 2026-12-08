(() => {
  'use strict';
  function attach(outer, image, limits, send) {
    outer.classList.add('graph-canvas');
    const viewport = document.createElement('div');
    viewport.className = 'graph-viewport';
    outer.append(viewport);
    viewport.append(image);
    const grip = document.createElement('div');
    grip.className = 'graph-viewport-grip';
    grip.tabIndex = 0;
    grip.setAttribute('role', 'separator');
    grip.setAttribute('aria-orientation', 'horizontal');
    grip.setAttribute('aria-label', 'Resize entity graph viewport');
    grip.setAttribute('aria-valuemin', limits.minimum);
    grip.setAttribute('aria-valuemax', limits.maximum);
    outer.append(grip);
    let height = limits.height, drag = null, pending = null, disposed = false;
    let serverHeight = limits.height, requestedHeight = null;
    let publishedWidth = 0, publishedHeight = 0;
    function resize(next) {
      height = Math.min(limits.maximum, Math.max(limits.minimum, Math.round(next)));
      viewport.style.height = height + 'px';
      grip.setAttribute('aria-valuenow', height);
    }
    function publish() {
      if (disposed || !viewport.isConnected) return;
      const width = Math.round(viewport.clientWidth);
      if (width < 160 || (width === publishedWidth && height === publishedHeight)) return;
      publishedWidth = width;
      publishedHeight = height;
      if (height !== serverHeight) requestedHeight = height;
      send({ width, height });
    }
    function queue() {
      clearTimeout(pending);
      pending = setTimeout(publish, 30);
    }
    function finish(cancel = false) {
      if (!drag) return;
      const previous = drag;
      drag = null;
      if (cancel) resize(previous.height);
      if (grip.hasPointerCapture(previous.pointer)) grip.releasePointerCapture(previous.pointer);
      publish();
    }
    grip.addEventListener('pointerdown', event => {
      if (event.button !== 0 || drag) return;
      event.preventDefault();
      grip.focus({ preventScroll: true });
      drag = { pointer: event.pointerId, y: event.clientY, height };
      grip.setPointerCapture(event.pointerId);
    });
    grip.addEventListener('pointermove', event => {
      if (!drag || drag.pointer !== event.pointerId) return;
      if (!(event.buttons & 1)) { finish(); return; }
      resize(drag.height + event.clientY - drag.y);
      queue();
    });
    grip.addEventListener('pointerup', () => finish());
    grip.addEventListener('pointercancel', () => finish(true));
    grip.addEventListener('lostpointercapture', () => finish());
    const blur = () => finish();
    window.addEventListener('blur', blur);
    grip.addEventListener('keydown', event => {
      const amount = event.shiftKey ? 60 : 20;
      if (!['ArrowUp', 'ArrowDown', 'Home', 'End'].includes(event.key)) return;
      event.preventDefault();
      resize(event.key === 'Home' ? limits.minimum : event.key === 'End' ? limits.maximum : height + (event.key === 'ArrowUp' ? -amount : amount));
      publish();
    });
    const observer = new ResizeObserver(queue);
    observer.observe(viewport);
    resize(height);
    return {
      image,
      update(state) {
        // SVG pixels remain CSS pixels. A wider viewport reveals more of the
        // same graph; it never stretches an old SVG viewBox to fit its width.
        image.style.width = state.viewport.width + 'px';
        image.style.height = state.viewport.height + 'px';
        serverHeight = state.viewport.height;
        if (requestedHeight === serverHeight) requestedHeight = null;
        if (!drag && requestedHeight === null) resize(serverHeight);
        queue();
      },
      dispose() {
        disposed = true;
        clearTimeout(pending);
        observer.disconnect();
        window.removeEventListener('blur', blur);
        finish(true);
      }
    };
  }
  window.labplusGraphViewport = { attach };
})();
