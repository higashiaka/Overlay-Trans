// Deadlines start when a translation reaches the renderer, including in delayed playback.
globalThis.OverlayTransReading ??= class {
  reset() {
    this.last = undefined;
    this.previous = undefined;
  }

  present(cue, now = Date.now()) {
    const id = cue.segment_id;
    if (!id) this.reset();
    if (this.last && this.last.id !== id) {
      this.previous = this.last;
      this.last = undefined;
    }
    if (this.previous?.until <= now) this.previous = undefined;
    if (id && ["deepl", "llm"].includes(cue.engine)) {
      const length = Array.from(cue.translation.replace(/\s/g,"")).length;
      const duration = Math.max(2500, Math.min(6000, 1400 + 120 * length));
      this.last = {id, text:cue.translation, until:now+duration};
    }
    return {
      previous:this.previous?.text,
      previousMs:(this.previous?.until ?? now) - now,
      minimumMs:Math.max(0,(this.last?.until ?? now) - now,(this.previous?.until ?? now) - now)
    };
  }
};
