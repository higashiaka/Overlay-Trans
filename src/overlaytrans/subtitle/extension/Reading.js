// Deadlines start when a translation reaches the renderer, including in delayed playback.
globalThis.OverlayTransReading ??= class {
  reset() {
    this.last = this.previous = this.id = this.before = this.read = undefined;
  }

  present(cue, now = Date.now()) {
    const id = cue.segment_id;
    if (!id) this.reset();
    if (this.id !== id) {
      this.before = this.id;
      this.id = id;
      if (this.last) this.previous = this.last;
      this.last = undefined;
    }
    if (id && this.translated(cue)) {
      this.last = { id, text: cue.translation, until: now + this.duration(cue) };
      this.read = id;
    }
    return this.visible(now);
  }

  // A translation can arrive after the next utterance has appeared. Show it on the
  // previous line, but never bring back a line that has already had its reading time.
  amend(cue, now = Date.now()) {
    const id = cue.segment_id;
    if (!this.translated(cue) || !(id < this.id) || id < (this.before ?? 0)) return;
    const shown = this.previous?.until > now ? this.previous : undefined;
    if (shown?.id === id ? shown.text === cue.translation : this.read >= id) return;
    this.previous = { id, text: cue.translation, until: shown?.id === id ?
      Math.max(shown.until, now + 2500) : now + this.duration(cue) };
    this.read = Math.max(this.read ?? 0, id);
    return this.visible(now);
  }

  translated(cue) {
    return ["deepl", "llm"].includes(cue.engine);
  }

  duration(cue) {
    const length = Array.from(cue.translation.replace(/\s/g, "")).length;
    return Math.max(2500, Math.min(6000, 1400 + 120 * length));
  }

  visible(now) {
    if (this.previous?.until <= now) this.previous = undefined;
    return {
      previous: this.previous?.text,
      previousMs: (this.previous?.until ?? now) - now,
      minimumMs: Math.max(0, (this.last?.until ?? now) - now, (this.previous?.until ?? now) - now)
    };
  }
};
