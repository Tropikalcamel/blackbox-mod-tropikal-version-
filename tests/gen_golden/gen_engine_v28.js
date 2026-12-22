"use strict";

const GEN_MAX_STEPS = 64, GEN_MAX_CELLS = 16, GEN_SPREAD_COUNT = 6;
const COUPLE_INTERLOCK=0, COUPLE_INDEPENDENT=1, COUPLE_GHOST_REPLY=2, COUPLE_GAP_FILL=3, COUPLE_UNISON_CADENCE=4, COUPLE_CADENCE=5;

const PART_TABLE = [
  [2,[2]],[3,[3]],[4,[2,2]],[5,[2,3]],[6,[3,3]],[7,[3,4]],[8,[4,4]],
  [9,[2,2,2,3]],[10,[2,3,2,3]],[11,[3,4,4]],[12,[4,4,4]],[13,[3,4,3,3]],
  [14,[4,4,3,3]],[15,[4,4,4,3]],[16,[4,4,4,4]]
];
// Grouping alternatives per meter: array of {name, cells} options.
// Index 0 = default (matches PART_TABLE). Additional options = canonical ME partitions.
const GROUPING_TABLE = {
  2:  [{name:'2',cells:[2]}],
  3:  [{name:'3',cells:[3]}],
  4:  [{name:'2+2',cells:[2,2]},{name:'3+1',cells:[3,1]}],
  5:  [{name:'2+3',cells:[2,3]},{name:'3+2',cells:[3,2]}],
  6:  [{name:'3+3',cells:[3,3]},{name:'2+2+2',cells:[2,2,2]},{name:'4+2',cells:[4,2]}],
  7:  [{name:'3+4',cells:[3,4]},{name:'2+2+3',cells:[2,2,3]},{name:'4+3',cells:[4,3]}],
  8:  [{name:'Even',cells:[4,4]},{name:'Tresillo',cells:[3,3,2]},{name:'Additive',cells:[2,3,3]}],
  9:  [{name:'2+2+2+3',cells:[2,2,2,3]},{name:'3+3+3',cells:[3,3,3]},{name:'2+3+2+2',cells:[2,3,2,2]}],
  10: [{name:'2+3+2+3',cells:[2,3,2,3]},{name:'3+3+2+2',cells:[3,3,2,2]},{name:'4+3+3',cells:[4,3,3]}],
  11: [{name:'3+4+4',cells:[3,4,4]},{name:'2+3+3+3',cells:[2,3,3,3]},{name:'4+3+4',cells:[4,3,4]}],
  12: [{name:'4+4+4',cells:[4,4,4]},{name:'3+3+3+3',cells:[3,3,3,3]},{name:'2+3+4+3',cells:[2,3,4,3]}],
  13: [{name:'3+4+3+3',cells:[3,4,3,3]},{name:'4+3+3+3',cells:[4,3,3,3]},{name:'3+3+4+3',cells:[3,3,4,3]}],
  14: [{name:'4+4+3+3',cells:[4,4,3,3]},{name:'3+4+4+3',cells:[3,4,4,3]},{name:'4+3+4+3',cells:[4,3,4,3]}],
  15: [{name:'4+4+4+3',cells:[4,4,4,3]},{name:'3+4+4+4',cells:[3,4,4,4]},{name:'3+3+3+3+3',cells:[3,3,3,3,3]}],
  16: [{name:'Even',cells:[4,4,4,4]},{name:'Tresillo',cells:[3,3,2,3,3,2]},{name:'Additive',cells:[2,3,3,2,3,3]}],
};
const TRI_TABLE = [
  [2,[2]],[3,[3]],[4,[3,1]],[5,[3,2]],[6,[2,2,2]],[7,[3,2,2]],[8,[3,3,2]],
  [9,[3,3,3]],[10,[3,3,2,2]],[11,[3,3,3,2]],[12,[3,3,3,3]],[13,[3,3,3,2,2]],
  [14,[3,3,3,3,2]],[15,[3,3,3,3,3]],[16,[3,3,3,3,2,2]]
];

function partition(num, table, groupIdx) {
  // If grouping is set and this is the straight table, use GROUPING_TABLE
  if (table === PART_TABLE && groupIdx !== undefined && groupIdx > 0) {
    const opts = GROUPING_TABLE[num];
    if (opts && groupIdx < opts.length) return opts[groupIdx].cells.slice();
  }
  for (const [b,c] of table) if (b === num) return c.slice();
  if (table === TRI_TABLE) return [num];
  const cs = 4, r = []; let left = num;
  while (left > 0 && r.length < GEN_MAX_CELLS) { const s = Math.min(cs, left); r.push(s); left -= s; }
  return r;
}

function xor32(s) { s = s|0; s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return s >>> 0; }
function stepHash(seed, step) { return xor32((seed ^ (step * 2654435761 >>> 0)) >>> 0); }

function buildWeightBed(len, cells) {
  const w = new Uint8Array(len); let pos = 0;
  for (const clen of cells) { if (!clen) continue;
    for (let s = 0; s < clen && pos < len; s++, pos++) {
      if (s === 0) w[pos] = 255;
      else { let v = 192; if (clen > 2) v = 192 - Math.ceil((128*(s-1))/(clen-1)); if (v < 64) v = 64; w[pos] = v; }
    }
  }
  while (pos < len) w[pos++] = 32;
  return w;
}

function buildGridBed(len, cellsStr, cellsTri, grid) {
  if (grid === 0) return buildWeightBed(len, cellsStr);
  if (grid >= 1000) return buildWeightBed(len, cellsTri);
  const ws = buildWeightBed(len, cellsStr), wt = buildWeightBed(len, cellsTri);
  const r = new Uint8Array(len);
  for (let s = 0; s < len; s++) r[s] = Math.min(255, ((1000-grid)*ws[s] + grid*wt[s])/1000|0);
  return r;
}

function genStraight(step, len, nhits, weight) {
  if (!nhits || !len) return 0;
  const w = weight[step]; let rank = 0;
  for (let i = 0; i < len; i++) if (weight[i] > w || (weight[i] === w && i < step)) rank++;
  return rank < nhits ? 1 : 0;
}
function genEuclid(step, len, nhits) {
  if (!nhits || !len) return 0; if (nhits >= len) return 1;
  return ((step * nhits) % len) < nhits ? 1 : 0;
}
function genThueMorse(step) { let v = step; v ^= v>>4; v ^= v>>2; v ^= v>>1; return v & 1; }
function genRudinShapiro(step) { let v = step, p = 0; while (v >= 2) { if ((v&3)===3) p++; v >>= 1; } return p & 1; }
function genCantor(step, len) {
  if (len <= 3) return 1; let s = step, n = len;
  while (n >= 3) { const t = (n/3)|0; if (!t) break; if ((s/t|0) === 1) return 0; s %= t; n = t; }
  return 1;
}
function genCA(step, len, seed) {
  if (!len) return 0;
  let row = new Uint8Array(len); row[seed % len] = 1;
  const tmp = new Uint8Array(len);
  for (let g = 0; g < (step & 7); g++) {
    for (let i = 0; i < len; i++) tmp[i] = row[(i+len-1)%len] ^ row[(i+1)%len];
    row.set(tmp);
  }
  return row[step % len];
}

const spreadFns = [
  (s,l,n,seed,w) => genStraight(s,l,n,w),
  (s,l,n) => genEuclid(s,l,n),
  (s) => genThueMorse(s),
  (s) => genRudinShapiro(s),
  (s,l) => genCantor(s,l),
  (s,l,n,seed) => genCA(s,l,seed),
];

function evalLane(density, spread, rotation, life, length, seed, grid, cellsStr, cellsTri) {
  if (!length) return { weight: [], hits: [], orn: [], gate: [], prob: [] };
  const weight = buildGridBed(length, cellsStr, cellsTri, grid);
  let nhits = (density * length + 500) / 1000 | 0;
  if (nhits > length) nhits = length;
  const seg = GEN_SPREAD_COUNT - 1, segSize = 1000 / seg | 0;
  let chainIdx = spread / segSize | 0; if (chainIdx >= seg) chainIdx = seg - 1;
  const frac = spread - chainIdx * segSize, frac1000 = frac * 1000 / segSize | 0;
  const genA = chainIdx, genB = Math.min(chainIdx + 1, GEN_SPREAD_COUNT - 1);
  const hits = new Uint8Array(length);
  for (let s = 0; s < length; s++) {
    const h = stepHash(seed, s), useB = (h % 1000) < frac1000, g = useB ? genB : genA;
    const hit = spreadFns[g](s, length, nhits, seed, weight);
    hits[s] = (hit && nhits > 0) ? 100 : 0;
  }
  let actual = 0; for (let s = 0; s < length; s++) if (hits[s]) actual++;
  while (actual > nhits) {
    let worst = 256, wi = 0;
    for (let s = 0; s < length; s++) if (hits[s] && weight[s] < worst) { worst = weight[s]; wi = s; }
    hits[wi] = 0; actual--;
  }
  if (rotation !== 0) {
    const tmp = new Uint8Array(length);
    let rot = rotation % length; if (rot < 0) rot += length;
    for (let s = 0; s < length; s++) tmp[(s + rot) % length] = hits[s];
    hits.set(tmp);
  }
  return { weight: Array.from(weight), hits: Array.from(hits), orn: new Array(length).fill(0),
           gate: new Array(length).fill(1), prob: new Array(length).fill(100), ratchet: new Array(length).fill(0) };
}

function evalLife(lane, cells, barPhase, ghostMin, ghostSpan) {
  const len = lane.hits.length, life = (lane.life == null) ? 500 : lane.life;
  let cpos = 0, ci = 0;
  for (let s = 0; s < len; s++) {
    while (ci < cells.length && cpos + cells[ci] <= s && ci + 1 < cells.length) { cpos += cells[ci]; ci++; }
    const clen = ci < cells.length ? cells[ci] : 4;
    let g = (life * clen + 500) / 1000 | 0;
    if (g === 0 && lane.hits[s]) g = 1; if (g > 255) g = 255;
    lane.gate[s] = g;
  }
  for (let s = 0; s < len; s++) lane.orn[s] = 0;
  const dist = life - 500; let ghostPct = 0;
  if (dist > -500 && dist < 500) ghostPct = 100 - (dist * dist / 2500 | 0);
  if (ghostPct > 0) {
    let nGhosts = (ghostPct * len + 50) / 100 | 0; if (nGhosts > len) nGhosts = len;
    const gaps = [], scores = [];
    for (let s = 0; s < len; s++) if (!lane.hits[s]) gaps.push(s);
    if (nGhosts > gaps.length) nGhosts = gaps.length;
    for (const s of gaps) {
      let sc = 0;
      if (lane.hits[(s+len-1)%len]) sc += 2; if (lane.hits[(s+1)%len]) sc += 2;
      sc += lane.weight[s] >> 6; scores.push(sc);
    }
    const placed = new Set();
    for (let p = 0; p < nGhosts; p++) {
      let best = 0, bi = 0;
      for (let i = 0; i < gaps.length; i++) if (!placed.has(gaps[i]) && scores[i] > best) { best = scores[i]; bi = i; }
      if (!best && p) break;
      placed.add(gaps[bi]);
      const h = stepHash(lane.seed, gaps[bi]);
      lane.orn[gaps[bi]] = ghostMin + (h % (ghostSpan + 1));
    }
  }
  for (let s = 0; s < len; s++) {
    if (life <= 50 || life >= 950) { lane.prob[s] = 100; }
    else if (life < 350) {
      const cl = life - 50;
      if (cl < 150) { lane.prob[s] = (barPhase & 3) === 3 ? 50 + (s & 1) * 25 : 100; }
      else { lane.prob[s] = ((barPhase & 1) === 1 && lane.weight[s] < 192) ? 70 : 100; }
    } else if (life < 650) {
      const h = stepHash((lane.seed ^ 0x50524F42) >>> 0, s);
      const base = 60 + (lane.weight[s] * 35 / 255 | 0);
      lane.prob[s] = Math.min(100, base - 10 + h % 20);
    } else {
      let rising = (life - 650) * 100 / 300 | 0; if (rising > 100) rising = 100;
      const h = stepHash((lane.seed ^ 0x50524F42) >>> 0, s);
      let organic = 60 + (lane.weight[s] * 35 / 255 | 0) - 10 + h % 20;
      if (organic > 100) organic = 100;
      lane.prob[s] = organic + (100 - organic) * rising / 100 | 0;
    }
  }
  // Tak ratchet bursts: Spread > 700, low chance (20-40%), on hits with decent weight
  const spread = lane.spread || 0;
  if (spread > 700) {
    
    const chance = 20 + (((spread - 700) * 20 / 300) | 0); // 20-40%, integer
    for (let s = 0; s < len; s++) {
      if (lane.hits[s] && lane.weight[s] > 128) {
        const h = stepHash((lane.seed ^ 0x42555253) >>> 0, s + barPhase * 71);
        if ((h % 100) < chance) {
          lane.ratchet[s] = ((h % 100) * 10 < chance * 3) ? 2 : 1;
        }
      }
    }
  }
}

function evalDrive(lane, cells, barPhase) {
  const len = lane.hits.length, drive = lane.drive || 0;
  lane.ratchet = new Array(len).fill(0);
  // gate: Düm always medium-long (no staccato/legato axis)
  let cpos = 0, ci = 0;
  for (let s = 0; s < len; s++) {
    while (ci < cells.length && cpos + cells[ci] <= s && ci + 1 < cells.length) { cpos += cells[ci]; ci++; }
    const clen = ci < cells.length ? cells[ci] : 4;
    lane.gate[s] = Math.max(1, (clen * 3 / 4) | 0);
  }
  // no ghost fills for Düm
  for (let s = 0; s < len; s++) lane.orn[s] = 0;
  // adjacent-hit velocity dip (always active): second of consecutive hits drops 5-15
  for (let s = 0; s < len; s++) {
    if (lane.hits[s] && lane.hits[(s + len - 1) % len]) {
      lane.hits[s] = Math.max(70, lane.hits[s] - 5 - (stepHash(lane.seed, s) % 11));
    }
  }
  if (drive === 0) { for (let s = 0; s < len; s++) lane.prob[s] = 100; return; }
  // Drive 1-333: accent from weight bed (velocity shaped by weight)
  const accentDd = Math.min(drive, 333);
  for (let s = 0; s < len; s++) {
    if (lane.hits[s]) {
      
      const drop = ((255 - lane.weight[s]) * 25 * accentDd / (255 * 333)) | 0;
      lane.hits[s] = Math.max(60, lane.hits[s] - drop);
    }
  }
  // Drive 334-666: add probability variation (evolving bar by bar)
  if (drive > 333) {
    const probDd = Math.min(drive - 333, 333);
    for (let s = 0; s < len; s++) {
      if (lane.weight[s] < 192) {
        const h = stepHash((lane.seed ^ 0x44525642) >>> 0, s + barPhase * 97);
        const drop = (probDd * 40 * (255 - lane.weight[s]) / (333 * 255)) | 0;
        lane.prob[s] = Math.max(50, 100 - drop + (h % 15));
      } else {
        lane.prob[s] = 100;
      }
    }
  } else {
    for (let s = 0; s < len; s++) lane.prob[s] = 100;
  }
  // Drive 667-1000: ratchet chance on strong beats
  if (drive > 666) {
    const rd = drive - 666; // 1..334
    for (let s = 0; s < len; s++) {
      if (lane.hits[s] && lane.weight[s] > 160) {
        const h = stepHash((lane.seed ^ 0x52415443) >>> 0, s + barPhase * 53);
        if ((h % 100) * 334 < rd * 60) {
          lane.ratchet[s] = ((h % 100) * 334 < rd * 20) ? 2 : 1;
        }
      }
    }
  }
}

function biasResponse(dumHits, dumWeight, takWeight, len, mode, cells) {
  if (mode === COUPLE_INTERLOCK || mode === COUPLE_INDEPENDENT) return;
  if (mode === COUPLE_GHOST_REPLY) {
    // Cell-aware reply: find the next weak beat in the cell, boost proportional to Düm weight
    let cpos = 0, ci = 0;
    for (let s = 0; s < len; s++) {
      while (ci < cells.length && cpos + cells[ci] <= s && ci + 1 < cells.length) { cpos += cells[ci]; ci++; }
      if (!dumHits[s]) continue;
      const clen = ci < cells.length ? cells[ci] : 4;
      const posInCell = s - cpos;
      // reply targets: offbeat within the cell (halfway point), then next steps
      const boost = 40 + ((dumWeight[s] || 128) * 50 / 255) | 0; // 40-90 based on Düm weight
      const half = (clen >> 1) || 1;
      // primary reply: halfway into cell from Düm hit
      const r1 = (s + half) % len;
      takWeight[r1] = Math.min(255, takWeight[r1] + boost);
      // secondary reply: one step after Düm (if different from r1), weaker
      const r2 = (s + 1) % len;
      if (r2 !== r1) takWeight[r2] = Math.min(255, takWeight[r2] + (boost >> 1));
    }
  } else if (mode === COUPLE_GAP_FILL) {
    for (let s = 0; s < len; s++) if (!dumHits[s]) takWeight[s] = Math.min(255, takWeight[s]+60);
  } else if (mode === COUPLE_UNISON_CADENCE) {
    // Boost Tak weight at cell heads so both lanes converge there
    let cpos = 0;
    for (let ci = 0; ci < cells.length; ci++) {
      const head = cpos % len;
      takWeight[head] = Math.min(255, takWeight[head] + 100);
      cpos += cells[ci];
    }
  } else if (mode === COUPLE_CADENCE) {
    // Cadence: Tak weight shifts across the bar — off-beat in first half, drifting toward on-beat in second half.
    // Solves maqsum, baladi, sombati patterns where Tak syncopates early then cadences late.
    const barLen = Math.min(state.meter, len) || len; // per bar (meter), like clap
    // Build cell head set
    const isHead = new Uint8Array(len);
    let cp = 0;
    for (const c of cells) { if (cp < len) isHead[cp] = 1; cp += c; }
    // For each bar in the sequence
    for (let barStart = 0; barStart < len; barStart += barLen) {
      const barEnd = Math.min(barStart + barLen, len);
      for (let s = barStart; s < barEnd; s++) {
        const posInBar = (s - barStart) / barLen; // 0.0 .. ~1.0
        // cadence strength: 0 at bar start, ramps up in second half
        const cadN = 2 * (s - barStart) > barLen ? (2 * (s - barStart) - barLen) : 0; // 0..barLen
        if (isHead[s]) {
          // on-beat: boost in second half (pull Tak onto beats)
          const boost = (cadN * 80 / barLen) | 0;
          takWeight[s] = Math.min(255, takWeight[s] + boost);
        } else {
          // off-beat: slight suppress in second half (cadence resolves syncopation)
          const suppress = (cadN * 30 / barLen) | 0;
          takWeight[s] = Math.max(16, takWeight[s] - suppress);
        }
      }
    }
  }
}

function couple(dumHits, takHits, takOrn, len, mode, cells) {
  if (mode === COUPLE_INTERLOCK || mode === COUPLE_CADENCE) {
    for (let s = 0; s < len; s++) { if (dumHits[s] && takHits[s]) takHits[s] = 0; if (dumHits[s] && takOrn[s]) takOrn[s] = 0; }
  } else if (mode === COUPLE_UNISON_CADENCE) {
    // Build set of cell heads
    const isHead = new Uint8Array(len);
    let cpos = 0;
    for (let ci = 0; ci < cells.length; ci++) { isHead[cpos % len] = 1; cpos += cells[ci]; }
    for (let s = 0; s < len; s++) {
      if (isHead[s]) {
        // Cell head: both fire. If Düm has a hit, force Tak on too (unison)
        if (dumHits[s] && !takHits[s]) takHits[s] = 70;
      } else {
        // Between heads: Interlock (Düm wins)
        if (dumHits[s] && takHits[s]) takHits[s] = 0;
        if (dumHits[s] && takOrn[s]) takOrn[s] = 0;
      }
    }
  }
}

function evalClap(length, macro, cells, meter, grid, dumResult, takResult, coupling, seed) {
  const clap = new Array(length).fill(0);
  if (!macro) return clap;
  const barLen = meter;

  if (macro <= 99) {
    // ZONE 1 (1-99): half-time feel. Sparse at low end, 2 per bar at top, rotating.
    const rot = ((macro - 1) * barLen / 98) | 0;
    if (macro < 50) {
      // 1 clap every 2 bars — very half-time
      const period = barLen * 2;
      for (let s = rot % barLen; s < length; s += period) {
        if (s < length) clap[s] = 90;
      }
    } else {
      // 2 pulses per bar, half-time spacing (beat 1 + halfway), rotating
      const half = (barLen / 2) | 0;
      for (let barStart = 0; barStart < length; barStart += barLen) {
        const s1 = barStart + (rot % barLen);
        if (s1 < length) clap[s1] = 90;
        const s2 = barStart + ((rot + half) % barLen);
        if (s2 < length) clap[s2] = 82;
      }
    }
  } else if (macro <= 299) {
    // ZONE 2 (100-299): 4 pulses per bar, rotation continues toward 4th beat
    const rot = ((macro - 100) * barLen / 199) | 0;
    const quarter = (barLen / 4) | 0 || 1;
    for (let barStart = 0; barStart < length; barStart += barLen) {
      for (let p = 0; p < 4; p++) {
        const s = barStart + ((rot + p * quarter) % barLen);
        if (s < length) clap[s] = (p === 0) ? 90 : 85;
      }
    }
  } else if (macro <= 799) {
    // ZONE 3 (300-799): Coupled — clap derived from Düm+Tak weight beds + hits
    // Build a combined interest map: steps where Düm and Tak interact
    const interest = new Int32Array(length); // x512 fixed point
    const coupledDensity = 2 + (((macro - 300) * 4 / 499) | 0); // 2-6 hits per bar
    for (let s = 0; s < length; s++) {
      const dh = dumResult ? (dumResult.hits[s] || 0) : 0;
      const th = takResult ? (takResult.hits[s] || 0) : 0;
      const dw = dumResult ? (dumResult.weight[s] || 0) : 0;
      const tw = takResult ? (takResult.weight[s] || 0) : 0;
      // Interest peaks at: gaps between both lanes, strong weight positions, coupling intersections
      if (dh && th) interest[s] += 3 * 512; // both fire = strong accent point
      else if (dh || th) interest[s] += 1 * 512; // one fires = moderate
      else interest[s] += 2 * 512; // gap = fill opportunity
      interest[s] += (dw + tw); // weight adds 0-1 (x512 scale)
      // coupling-aware: Ghost Reply and Cadence create interesting off-beat slots
      if (coupling === COUPLE_GHOST_REPLY || coupling === COUPLE_CADENCE) {
        if (!dh && !th) interest[s] += 512; // gaps more interesting in reply/cadence modes
      }
    }
    // Pick top N positions per bar
    for (let barStart = 0; barStart < length; barStart += barLen) {
      const barEnd = Math.min(barStart + barLen, length);
      const slots = [];
      for (let s = barStart; s < barEnd; s++) slots.push({s, v: interest[s]});
      slots.sort((a, b) => b.v - a.v);
      const nHits = Math.min(coupledDensity, slots.length);
      for (let i = 0; i < nHits; i++) {
        const h = stepHash(seed || 0xC1A9, slots[i].s);
        clap[slots[i].s] = (i === 0) ? 90 : 80 + (h % 10);
      }
    }
  } else {
    // ZONE 4 (800-1000): 3 claps per bar on cell heads, accent + micro-velocity jitter
    // Place on first 3 cell heads (or evenly if fewer cells)
    const jitterN = macro - 800; // 0..200, more jitter toward 1000
    for (let barStart = 0; barStart < length; barStart += barLen) {
      let cpos = 0;
      let placed = 0;
      for (let ci = 0; ci < cells.length && placed < 3; ci++) {
        const s = barStart + cpos;
        if (s >= length) break;
        const h = stepHash(seed || 0xC1A9, s + barStart);
        // accent: beat 1 strongest, then descending
        const baseVel = placed === 0 ? 95 : (placed === 1 ? 88 : 82);
        // micro-velocity jitter: ±(jitterAmt * 8)
        const jitter200 = ((h % 17) - 8) * jitterN;
        clap[s] = Math.max(70, Math.min(100, ((baseVel * 200 + jitter200) / 200) | 0));
        cpos += cells[ci % cells.length];
        placed++;
      }
    }
  }
  return clap;
}

// ---- state ----
let state = {
  dum: { density: 250, spread: 0, rotation: 0, drive: 0, seed: 0x44554D31 },
  tak: { density: 375, spread: 0, rotation: 0, life: 500, seed: 0x54414B31 },
  grid: 0, clapMacro: 0, coupling: 0, dyn: 50, meter: 8, grouping: 0, seqLength: 16, barPhase: 0,
};
let computed = { dum: null, tak: null, clap: null, cellsStr: [], cellsTri: [], length: 16 };

function extendCells(baseCells, targetLen) {
  const r = []; let pos = 0, ci = 0;
  while (pos < targetLen) {
    const c = baseCells[ci % baseCells.length];
    const rem = targetLen - pos;
    r.push(Math.min(c, rem));
    pos += c; ci++;
  }
  return r;
}

function evaluate() {
  const len = state.seqLength;
  const baseStr = partition(state.meter, PART_TABLE, state.grouping);
  const baseTri = partition(state.meter, TRI_TABLE);
  const cellsStr = extendCells(baseStr, len);
  const cellsTri = extendCells(baseTri, len);
  computed.cellsStr = cellsStr; computed.cellsTri = cellsTri; computed.length = len;
  // Grid-blended cells: interpolate straight↔triplet, round, fix sum
  const g01 = state.grid / 1000;
  const nCells = Math.max(cellsStr.length, cellsTri.length);
  const cellsBlend = [];
  let bsum = 0;
  for (let i = 0; i < nCells; i++) {
    const sv = i < cellsStr.length ? cellsStr[i] : cellsStr[cellsStr.length - 1];
    const tv = i < cellsTri.length ? cellsTri[i] : cellsTri[cellsTri.length - 1];
    const v = Math.floor(((1000 - state.grid) * sv + state.grid * tv + 500) / 1000);
    cellsBlend.push(Math.max(1, v));
    bsum += Math.max(1, v);
  }
  // adjust last cell so total = len
  if (bsum !== len && cellsBlend.length) cellsBlend[cellsBlend.length - 1] += len - bsum;
  computed.cellsBlend = cellsBlend;

  const takGrid = Math.min(1000, state.grid + 50);
  // spread mutation: Dyn controls rate + amplitude. 0=static, 50=Düm every 4 bars, 100=every bar.
  const dyn = state.dyn;
  const dynAmp = dyn * 2; // 0=static, 50=±100, 100=±200
  // Düm rate: lerp 8 bars (dyn 1) → 4 bars (dyn 50) → 1 bar (dyn 100)
  const dumBars = dyn > 0 ? Math.max(1, ((800 - 7 * dyn + 50) / 100) | 0) : 0;
  const takBars = dyn > 0 ? Math.max(1, (dumBars + 1) >> 1) : 0;
  const dumEpoch = dumBars ? (barCount / dumBars | 0) : 0;
  const takEpoch = takBars ? (barCount / takBars | 0) : 0;
  const dumDrift = (dyn && dumBars) ? (xor32((state.dum.seed ^ (dumEpoch * 0x9E3779B9)) >>> 0) % (dynAmp * 2 + 1)) - dynAmp : 0;
  const takDrift = (dyn && takBars) ? (xor32((state.tak.seed ^ (takEpoch * 0x9E3779B9)) >>> 0) % (dynAmp * 2 + 1)) - dynAmp : 0;
  const dumSpreadEff = Math.max(0, Math.min(1000, state.dum.spread + dumDrift));
  const takSpreadEff = Math.max(0, Math.min(1000, state.tak.spread + takDrift));
  let dum = evalLane(state.dum.density, dumSpreadEff, state.dum.rotation, 0,
                     len, state.dum.seed, state.grid, cellsStr, cellsTri);
  dum.drive = state.dum.drive; dum.seed = state.dum.seed;
  let tak = evalLane(state.tak.density, takSpreadEff, state.tak.rotation, state.tak.life,
                     len, state.tak.seed, takGrid, cellsStr, cellsTri);
  tak.life = state.tak.life; tak.seed = state.tak.seed; tak.spread = state.tak.spread;

  // coupling bias
  if (state.coupling === COUPLE_GHOST_REPLY || state.coupling === COUPLE_GAP_FILL || state.coupling === COUPLE_UNISON_CADENCE || state.coupling === COUPLE_CADENCE) {
    biasResponse(dum.hits, dum.weight, tak.weight, len, state.coupling, cellsBlend);
    // re-evaluate Tak with biased weight bed
    const nhits2 = (state.tak.density * len + 500) / 1000 | 0;
    const seg = GEN_SPREAD_COUNT - 1, segSize = 1000 / seg | 0;
    let ci2 = takSpreadEff / segSize | 0; if (ci2 >= seg) ci2 = seg - 1;
    const frac2 = takSpreadEff - ci2 * segSize, f1k = frac2 * 1000 / segSize | 0;
    const gA = ci2, gB = Math.min(ci2 + 1, GEN_SPREAD_COUNT - 1);
    for (let s = 0; s < len; s++) {
      const h = stepHash(state.tak.seed, s), ub = (h % 1000) < f1k, g = ub ? gB : gA;
      tak.hits[s] = (spreadFns[g](s, len, nhits2, state.tak.seed, tak.weight) && nhits2) ? 100 : 0;
    }
    let act = 0; for (let s = 0; s < len; s++) if (tak.hits[s]) act++;
    while (act > nhits2) {
      let wst = 256, wi = 0;
      for (let s = 0; s < len; s++) if (tak.hits[s] && tak.weight[s] < wst) { wst = tak.weight[s]; wi = s; }
      tak.hits[wi] = 0; act--;
    }
    if (state.tak.rotation) {
      const tmp = new Uint8Array(len); let rot = state.tak.rotation % len; if (rot < 0) rot += len;
      for (let s = 0; s < len; s++) tmp[(s + rot) % len] = tak.hits[s];
      tak.hits = Array.from(tmp);
    }
  }

  couple(dum.hits, tak.hits, tak.orn, len, state.coupling, cellsBlend);
  evalDrive(dum, cellsBlend, state.barPhase);
  evalLife(tak, cellsBlend, state.barPhase, 40, 40);
  const clap = evalClap(len, state.clapMacro, cellsBlend, state.meter, state.grid, dum, tak, state.coupling, state.dum.seed ^ 0xC1A90000);
  computed.dum = dum; computed.tak = tak; computed.clap = clap;
}


let barCount=0; let melodicMode=false;
module.exports={state,computed,evaluate,setBar:(n)=>{barCount=n;state.barPhase=n&3;},xor32};
