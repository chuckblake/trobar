// SPDX-License-Identifier: GPL-3.0-only
// TROBAR's tests, on the emulator's WebAssembly (the same code as on the FM-1, without its chip):
//   node tests/run_tests.mjs [out-dir]      (after ./fm1 build; tests/run_tests.sh does both)
// They press the panel, let time pass and look at the sound. With an out-dir they also keep WAVs and screens.
import fs from 'node:fs'
import { boot, ENC } from './emu.mjs'

const WASM = new URL('../build/web/firmware.wasm', import.meta.url).pathname
const OUT = process.argv[2]
let failed = 0
const ok = (cond, what, detail = '') => { console.log(`${cond ? 'ok  ' : 'FAIL'} ${what}${detail ? '  (' + detail + ')' : ''}`); if (!cond) failed++ }
const rms = (a, from = 0, to = a.length) => { let s = 0; for (let i = from; i < to; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, to - from)) }
const peak = (a) => a.reduce((m, v) => Math.max(m, Math.abs(v)), 0)
const hf = (a) => { let s = 0; for (let i = 1; i < a.length; i++) s += (a[i] - a[i - 1]) ** 2; return Math.sqrt(s / a.length) }   // how bright
function pitch(a, lo = 60, hi = 2000) {   // Hz, by autocorrelation over the middle of a
  const n = 8192, o = Math.floor(a.length / 3); let best = 0, bl = 0
  const ac = (l) => { let s = 0; for (let i = 0; i < n; i++) s += a[o + i] * a[o + i + l]; return s }
  for (let l = Math.floor(44100 / hi); l <= Math.ceil(44100 / lo); l++) { const v = ac(l); if (v > best * 1.02) { best = v; bl = l } }
  const y0 = ac(bl - 1), y1 = ac(bl), y2 = ac(bl + 1)
  return 44100 / (bl + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2))
}
const fast = (e, name, n) => { for (let i = 0; i < Math.abs(n); i++) { e.x.web_encoder(ENC[name], Math.sign(n)); e.run(10) } e.run(100) }
async function blank() {   // a fresh FM-1 with the blank song, mode FREE, no reverb
  const e = await boot(WASM)
  e.run(50); e.press('HOME'); e.turn('SELECT', 4); e.press('PLAY'); e.run(200)
  e.turn('ALGORITHM', -2); fast(e, 'KNOB4', -30); e.cut()
  return e
}

// 1. it starts with a song, PLAY plays it, nothing clips
{
  const e = await boot(WASM)
  e.run(100); ok(rms(e.cut().l) === 0, 'silent until something is pressed')
  if (OUT) e.screen(OUT + '/home.raw')
  e.press('PLAY'); e.run(12000)
  if (OUT) e.screen(OUT + '/playing.raw')
  const s = OUT ? e.wav(OUT + '/estampie.wav') : e.cut()
  ok(rms(s.l) > 0.02, 'PLAY plays the first song', 'rms ' + rms(s.l).toFixed(3))
  ok(peak(s.l) < 0.499 && peak(s.r) < 0.499, 'it does not clip', 'peak ' + (2 * peak(s.l)).toFixed(2) + ' of full scale')
  e.press('PLAY'); e.run(6000); e.cut(); e.run(500)
  ok(rms(e.cut().l) < 0.002, 'PLAY again stops it, and it falls silent')
}

// 2. the other two songs, from the CODEX
for (const [turns, name, ms] of [[2, 'vespers', 16000], [3, 'market-day', 9000]]) {
  const e = await boot(WASM)
  e.run(50); e.press('HOME'); e.turn('SELECT', turns); e.press('PLAY'); e.cut(); e.run(ms)
  if (OUT) e.screen(OUT + `/${name}.raw`)
  const s = OUT ? e.wav(OUT + `/${name}.wav`) : e.cut()
  ok(rms(s.l) > 0.02 && peak(s.l) < 0.499, `the CODEX opens ${name} and plays it`, 'rms ' + rms(s.l).toFixed(3) + ', peak ' + (2 * peak(s.l)).toFixed(2))
}

// 3. every instrument sounds, in tune (key 16 is A4 = 440 Hz), and stops
{
  const e = await blank()
  const names = ['LUTE', 'HARP', 'GURDY', 'PIPES', 'FLUTE', 'ORGAN', 'MONKS', 'BELLS', 'PSALTERY', 'VIELLE', 'SHAWM', 'DULCIMER', 'CHIMES', 'CANTOR']
  for (let i = 0; i < names.length; i++) {
    if (i) e.turn('PRESETS', 1)
    e.run(3000); e.cut(); e.note(16, 700, 0); const s = e.cut().l
    const strongOctave = ['PSALTERY', 'GURDY', 'VIELLE', 'DULCIMER', 'CANTOR'].includes(names[i])   // (their octave is the loudest partial: look near A4 only)
    const f = pitch(s, strongOctave ? 400 : 200, strongOctave ? 480 : 1000), cents = 1200 * Math.log2(f / 440)
    const tuned = names[i] === 'BELLS' || names[i] === 'CHIMES' || names[i] === 'ORGAN' || Math.abs(cents) < 8   // (a bell is not harmonic; the organ has a pipe an octave below)
    ok(rms(s) > 0.004 && tuned, `${names[i]} sounds${names[i] === 'BELLS' ? '' : ' at A4'}`, `rms ${rms(s).toFixed(3)}, ${cents.toFixed(1)} cents`)
  }
  e.turn('PRESETS', 1); e.run(3000); e.cut()
  let quiet = 0
  for (let k = 0; k < 20; k++) { e.note(k, 60, 300); const s = e.cut().l; if (rms(s, 0, 6000) < 0.002) quiet++ }
  ok(quiet === 0, 'all twenty KIT sounds sound')
  if (OUT) e.screen(OUT + '/kit.raw')
}

// 4. REC writes what is played into the pattern, and it comes round again; SAVE keeps it over a power cycle
{
  const e = await blank()           // 100 BPM, 32 steps: a pass is 4.8 s
  e.press('REC'); e.press('PLAY'); e.run(590); e.note(7, 200, 0)   // (the click sounds while recording: it is in every pass)
  e.run(4800 - 590 - 200 - 40 - 300); e.press('REC'); e.cut()      // disarm before the second pass: no click in it
  e.run(300 + 4800); const pass = e.cut().l
  const at = (ms) => rms(pass, Math.round((300 + ms) * 44.1), Math.round((300 + ms + 150) * 44.1))
  ok(at(600) > 0.01 && at(2400) < 0.002, 'a recorded note plays on the next pass, on its step', `there ${at(600).toFixed(3)}, elsewhere ${at(2400).toFixed(4)}`)
  if (OUT) { e.press('SEQ'); e.run(100); e.screen(OUT + '/seq.raw'); e.press('SEQ') }
  const gen = e.x.web_store_gen()
  e.press('SAVE'); e.run(1500)
  ok(e.x.web_store_gen() !== gen && e.x.web_store_len() > 3000, 'SAVE writes the song', e.x.web_store_len() + ' bytes')
  const saved = Buffer.from(new Uint8Array(e.x.memory.buffer, e.x.web_store(), e.x.web_store_len()))
  const { instance } = await WebAssembly.instantiate(fs.readFileSync(WASM), {})   // another FM-1, with that flash
  new Uint8Array(instance.exports.memory.buffer, instance.exports.web_store(), saved.length).set(saved)
  instance.exports.web_store_set_len(saved.length)
  const e2 = await boot(WASM); new Uint8Array(e2.x.memory.buffer, e2.x.web_store(), saved.length).set(saved); e2.x.web_store_set_len(saved.length)
  e2.press('HOME'); e2.press('PLAY'); e2.run(200); e2.press('PLAY'); e2.cut(); e2.run(1200)   // CODEX: YOUR FOLIO, then play
  const s2 = e2.cut().l
  ok(rms(s2, Math.round(580 * 44.1), Math.round(800 * 44.1)) > 0.01, 'after a power cycle the saved song is in YOUR FOLIO')
  // EDIT + REC erases the track
  e.press('PLAY'); e.hold('EDIT', 1); e.press('REC'); e.hold('EDIT', 0); e.run(200); e.cut(); e.run(4800)
  ok(rms(e.cut().l) < 0.002, 'EDIT + REC erases the track')
}

// 5. the arpeggiator, the drone, the punch-ins, the mode, MIDI in
{
  const e = await blank()
  e.press('ARP'); e.run(1000); e.cut(); e.key(7, 1); e.key(11, 1); e.key(14, 1); e.run(1500); const s = e.cut().l; e.key(7, 0); e.key(11, 0); e.key(14, 0)
  let onsets = 0, prev = 0
  for (let i = 0; i + 441 < s.length; i += 441) { const v = rms(s, i, i + 441); if (v > 0.02 && v > prev * 1.6) onsets++; prev = v }
  ok(onsets >= 8 && onsets <= 12, 'ARP steps through a held chord, a note a step', onsets + ' notes in 1.5 s')
  for (let i = 0; i < 4; i++) e.press('ARP')
  e.run(3000); e.cut(); e.press('LFO'); e.run(1500); const d = e.cut().l
  ok(rms(d, 30000) > 0.01 && Math.abs(1200 * Math.log2(pitch(d, 50, 100) / 73.42)) < 15, 'LFO starts the drone, on the tonic (D)', pitch(d, 50, 100).toFixed(1) + ' Hz')
  e.cut(); e.run(500); const open = hf(e.cut().l)
  e.hold('FX', 1); e.key(2, 1); e.run(300); e.cut(); e.run(500); const dark = hf(e.cut().l); e.key(2, 0); e.hold('FX', 0)
  ok(dark < open * 0.7, 'FX + the second white key is DUNGEON: the highs go', `${open.toFixed(4)} -> ${dark.toFixed(4)}`)
  e.press('LFO'); e.run(3000); e.cut()
  e.turn('ALGORITHM', 2); e.run(2500); e.cut()   // DORIAN on D: the F# key (1) plays F
  e.note(1, 700, 0); const f = pitch(e.cut().l, 100, 400)
  ok(Math.abs(1200 * Math.log2(f / 174.61)) < 8, 'in a mode, a key outside it plays its lower neighbour', f.toFixed(1) + ' Hz')
  e.run(3000); e.cut(); e.midi(0x90, 69, 100); e.run(600); e.midi(0x80, 69, 0); const m = e.cut().l
  ok(Math.abs(1200 * Math.log2(pitch(m, 200, 1000) / 440)) < 8, 'a MIDI note plays')
}

// 6. chords: CHORDA makes a key play a chord from the mode, and STRUM spreads it
{
  const power = (a, hz) => { let re = 0, im = 0; for (let i = 0; i < a.length; i++) { const p = 2 * Math.PI * hz * i / 44100; re += a[i] * Math.cos(p); im += a[i] * Math.sin(p) } return Math.hypot(re, im) / a.length }
  const e = await blank()
  e.turn('ALGORITHM', 2)                                       // D DORIAN
  for (let i = 0; i < 4; i++) e.press('GLO')                   // TEMPUS, MODUS, MACHINA, CHORDA
  if (OUT) { e.turn('KNOB1', 2); e.screen(OUT + '/chorda.raw'); e.turn('KNOB1', -2) }
  e.press('HOME'); e.run(1500); e.cut()
  e.note(9, 600, 0); const one = e.cut().l                     // the D4 key alone
  for (let i = 0; i < 4; i++) e.press('GLO')
  e.turn('KNOB1', 2); e.press('HOME'); e.run(2500); e.cut()    // CHORD: TRIAD
  e.note(9, 600, 0); const tri = e.cut().l                     // D4 -> D F A
  const [d, f, fs, a] = [293.66, 349.23, 369.99, 440].map((hz) => power(tri, hz))
  ok(power(one, 349.23) < power(one, 293.66) * 0.1 && f > d * 0.25 && a > d * 0.25 && fs < f * 0.3, 'CHORD TRIAD: the D key plays D, F and A in D Dorian (a minor triad, from the mode)', `D ${d.toFixed(4)} F ${f.toFixed(4)} F# ${fs.toFixed(4)} A ${a.toFixed(4)}`)
  for (let i = 0; i < 4; i++) e.press('GLO')
  e.turn('KNOB3', 8); e.press('HOME'); e.run(2500); e.cut()    // STRUM 8: 80 ms a note
  e.key(9, 1); e.run(60); const early = power(e.cut().l, 440); e.run(300); const late = power(e.cut().l, 440); e.key(9, 0)
  ok(late > early * 4, 'STRUM: the top of the chord comes later', `A at once ${early.toFixed(5)}, after ${late.toFixed(5)}`)
}

console.log(failed ? `\n${failed} FAILED` : '\nall passed')
process.exit(failed ? 1 : 0)
