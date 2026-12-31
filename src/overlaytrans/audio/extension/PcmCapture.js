class PcmCapture extends AudioWorkletProcessor {
  constructor() {
    super();
    this.reset();
  }

  reset() {
    this.buffer = new ArrayBuffer(sampleRate / 10 * 2);
    this.pcm = new DataView(this.buffer);
    this.offset = 0;
  }

  process([channels]) {
    if (!channels?.length) return true;
    for (let frame = 0; frame < channels[0].length; frame++) {
      let mono = 0;
      for (const channel of channels) mono += channel[frame];
      mono = Math.max(-1, Math.min(1, mono / channels.length));
      this.pcm.setInt16(this.offset, mono * (mono < 0 ? 32768 : 32767), true);
      this.offset += 2;
      if (this.offset === this.buffer.byteLength) {
        this.port.postMessage(this.buffer, [this.buffer]);
        this.reset();
      }
    }
    return true;
  }
}

registerProcessor("pcm-capture", PcmCapture);
