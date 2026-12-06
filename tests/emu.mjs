// SPDX-License-Identifier: GPL-3.0-only
// Drives the emulator's WebAssembly (build/web/firmware.wasm) without a browser: press things, let time pass,
// keep the sound as WAV files and the screen as raw RGB565. Used by tests/run_tests.sh.
import fs from 'node:fs'

export const BTN = { 'OCT-': 0, 'OCT+': 1, FX: 2, SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 }
export const ENC = { SELECT: 0, ALGORITHM: 1, KNOB1: 2, KNOB2: 3, KNOB3: 4, KNOB4: 5, PRESETS: 6 }

export async function boot(path = 'build/web/firmware.wasm', master = 1023) {
  const { instance } = await WebAssembly.instantiate(fs.readFileSync(path), {})
  const x = instance.exports
  const e = { x, keys: 0, btns: 0, l: [], r: [], peak: 0 }
  x.web_master(master)
  x.web_boot()
  e.run = (ms) => {
    let n = Math.round(ms * 44.1)
    while (n > 0) {
      const k = Math.min(n, 256)
      x.web_render(k)
      const L = new Float32Array(x.memory.buffer, x.web_out_l(), k), R = new Float32Array(x.memory.buffer, x.web_out_r(), k)
      for (let i = 0; i < k; i++) {
        e.l.push(L[i]), e.r.push(R[i])
        e.peak = Math.max(e.peak, Math.abs(L[i]), Math.abs(R[i]))
      }
      n -= k
    }
  }
  e.key = (k, on) => { e.keys = on ? e.keys | (1 << k) : e.keys & ~(1 << k); x.web_keys(e.keys >>> 0) }
  e.hold = (name, on) => { e.btns = on ? e.btns | (1 << BTN[name]) : e.btns & ~(1 << BTN[name]); x.web_buttons(e.btns >>> 0) }
  e.press = (name) => { e.hold(name, 1); e.run(20); e.hold(name, 0); e.run(20) }
  e.turn = (name, n) => { for (let i = 0; i < Math.abs(n); i++) { x.web_encoder(ENC[name], Math.sign(n)); e.run(80) } }
  e.note = (k, ms, gap = 0) => { e.key(k, 1); e.run(ms); e.key(k, 0); e.run(gap) }
  e.midi = (st, d1, d2) => x.web_midi_in(st, d1, d2)
  e.cut = () => { const o = { l: e.l, r: e.r }; e.l = []; e.r = []; return o }
  e.screen = (file) => fs.writeFileSync(file, Buffer.from(new Uint8Array(x.memory.buffer, x.web_fb(), 240 * 240 * 2)))
  e.wav = (file, s = e.cut()) => {
    const n = s.l.length, b = Buffer.alloc(44 + n * 4)
    b.write('RIFF', 0); b.writeUInt32LE(36 + n * 4, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20)
    b.writeUInt16LE(2, 22); b.writeUInt32LE(44100, 24); b.writeUInt32LE(176400, 28); b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34)
    b.write('data', 36); b.writeUInt32LE(n * 4, 40)
    for (let i = 0; i < n; i++) {   // the emulator's floats are the FM-1's output 6 dB down: back up for the file
      b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(s.l[i] * 65534))), 44 + i * 4)
      b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(s.r[i] * 65534))), 46 + i * 4)
    }
    fs.writeFileSync(file, b)
    return s
  }
  e.log = () => { const p = x.web_log(); const m = new Uint8Array(x.memory.buffer, p, 256); let s = ''; for (let i = 0; m[i]; i++) s += String.fromCharCode(m[i]); return s }
  return e
}
