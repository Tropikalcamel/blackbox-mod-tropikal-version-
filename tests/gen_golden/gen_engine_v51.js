"use strict";
const GEN_MAX_STEPS = 64, GEN_MAX_CELLS = 16, GEN_SPREAD_COUNT = 6;
const COUPLE_INTERLOCK=0, COUPLE_INDEPENDENT=1, COUPLE_GHOST_REPLY=2, COUPLE_GAP_FILL=3, COUPLE_UNISON_CADENCE=4, COUPLE_CADENCE=5, COUPLE_CALL_ANSWER=6;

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
  pitch: { stab:500, evolve:0, evomode:0, clapUp:false, chordOn:true, lock:70, range:300, rangemode:0, octave:0, grav:0, gravdir:0, scale:23, root:2, motif:0, phrase:2, wire:0, orn:0, decay:180, legato:0, porta:0, intiqal:0, follow:0, clapOn:true, on:true, seed:0x50495431 },
  grid: 0, clapMacro: 0, coupling: 0, dyn: 50, meter: 8, grouping: 0, seqLength: 16, barPhase: 0,
};
let computed = { clapProb: null, pitch: null, dum: null, tak: null, clap: null, cellsStr: [], cellsTri: [], length: 16 };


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


// ---- PITCH ENGINE (integer-only, stateless per bar) ----
// v39: the unit's 106 Keys scales (stock 23 from FUN_0806e9dc, maqamat from Allami API data via ref/keys106.json).
// k = 12-TET keys (unit mask), a/d = ascending/descending keys (low to high), ac/dc = Allami cents from the tonic,
// g = ghammaz degree (1-based), q = tonic is a quarter tone, r = roots with Allami data.
const KEYS106 = [{"n":"Chromatic","k":[0,1,2,3,4,5,6,7,8,9,10,11]},{"n":"Major / Ajam","k":[0,2,4,5,7,9,11]},{"n":"Major Pent","k":[0,2,4,7,9]},{"n":"Minor","k":[0,2,3,5,7,8,10]},{"n":"Minor Pent","k":[0,3,5,7,10]},{"n":"Minor Blues","k":[0,3,5,6,7,10]},{"n":"Hijaz Kar","k":[0,1,4,5,7,8,11]},{"n":"Raga Todi","k":[0,1,3,6,7,8,11]},{"n":"Gypsy/NawaAthar","k":[0,2,3,6,7,8,11]},{"n":"Arabian","k":[0,2,4,5,6,8,10]},{"n":"Egyptian","k":[0,2,5,7,10]},{"n":"Miyakobushi","k":[0,1,5,7,8]},{"n":"Ryukyu","k":[0,4,5,7,11]},{"n":"Wholetone","k":[0,2,4,6,8,10]},{"n":"Diminish","k":[0,2,3,5,6,8,9,11]},{"n":"Harmonic Minor","k":[0,2,3,5,7,8,11]},{"n":"Mel Minor","k":[0,2,3,5,7,9,11]},{"n":"Dorian","k":[0,2,3,5,7,9,10]},{"n":"Phrygian / Kurd","k":[0,1,3,5,7,8,10]},{"n":"Lydian","k":[0,2,4,6,7,9,11]},{"n":"Mixolydian","k":[0,2,4,5,7,9,10]},{"n":"Aeolian","k":[0,2,3,5,7,8,10]},{"n":"Locrian / Iraq","k":[0,1,3,5,6,8,10]},{"n":"Rast","k":[0,2,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,354,498,702,906,1056],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":5,"q":0,"r":["C","D","D#","E","F","G","A","A#","B"],"f":"rast"},{"n":"Nahawand","k":[0,2,3,5,7,8,10,11],"a":[0,2,3,5,7,8,11],"ac":[0,204,294,498,702,816,1110],"d":[0,2,3,5,7,8,10],"dc":[0,204,294,498,702,816,996],"g":5,"q":0,"r":["C","E","F","G","A","B"],"f":"nahawand"},{"n":"Bayati","k":[0,2,3,5,7,8,9,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,702,792,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"bayyat"},{"n":"Bayati Shuri","k":[0,2,3,5,6,9,10]},{"n":"Saba","k":[0,2,3,4,7,8,10],"a":[0,2,3,4,7,8,10],"ac":[0,151,294,408,702,792,996],"d":[0,2,3,4,7,8,10],"dc":[0,151,294,408,702,792,996],"g":5,"q":0,"r":["C","D","E","F","G","A"],"f":"saba"},{"n":"Hijaz/PhrDom","k":[0,1,4,5,7,8,10],"a":[0,1,4,5,7,9,10],"ac":[0,90,408,498,702,853,996],"d":[0,1,4,5,7,8,10],"dc":[0,90,408,498,702,792,996],"g":4,"q":0,"r":["C","D","E","G","A"],"f":"hijaz"},{"n":"Nikriz","k":[0,2,3,6,7,9,10],"a":[0,2,3,6,7,9,10],"ac":[0,204,294,612,702,906,996],"d":[0,2,3,6,7,9,10],"dc":[0,204,294,612,702,906,996],"g":5,"q":0,"r":["C","C#","D","E","F","F#","G","G#","A#","B"],"f":"nikriz"},{"n":"Huzam","k":[0,1,3,4,7,8,10],"a":[0,1,3,4,7,8,10],"ac":[0,144,347,461,755,846,1049],"d":[0,1,3,4,7,8,10],"dc":[0,144,347,461,755,846,1049],"g":3,"q":1,"r":["C#","E","G#","B"],"f":"huzam"},{"n":"Suznak","k":[0,2,4,5,7,8,11],"a":[0,2,4,5,7,8,11],"ac":[0,204,354,498,702,816,1110],"d":[0,2,4,5,7,8,11],"dc":[0,204,354,498,702,816,1110],"g":5,"q":0,"r":["C","F","G","A#"],"f":"rast"},{"n":"User","k":[0,2,4,5,7,9,11]},{"n":"Ajam K","k":[0,1,2,3,5,7,8,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,702,792,996],"d":[0,1,3,5,7,8,10],"dc":[0,90,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F#","G","A","B"],"f":"bayyat"},{"n":"Ajam Ush","k":[0,2,4,5,7,9,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,408,498,702,906,1110],"d":[0,2,4,5,7,9,11],"dc":[0,204,408,498,702,906,1110],"g":5,"q":0,"r":["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"],"f":"ajam_ushayran"},{"n":"Ajam Ush S","k":[0,2,4,5,7,9,11],"a":[0,2,4,5,7,9,11],"ac":[0,234,438,498,732,936,1140],"d":[0,2,4,5,7,9,11],"dc":[0,234,438,498,732,936,1140],"g":5,"q":1,"r":["C","C#","D#","F","F#","G#","A#"],"f":"no_jins"},{"n":"Athar Kurd","k":[0,1,3,6,7,8,10,11],"a":[0,1,3,6,7,8,11],"ac":[0,114,294,612,702,816,1110],"d":[0,1,3,6,7,8,10],"dc":[0,114,294,612,702,816,996],"g":5,"q":0,"r":["C","E"],"f":"no_jins"},{"n":"Awj","k":[0,1,3,5,6,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,144,347,498,642,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,498,642,846,1049],"g":6,"q":1,"r":["C#","D","D#","E","F#","G#","A","A#","B"],"f":"awj"},{"n":"Awj Ara","k":[0,1,2,3,4,5,7,8,11],"a":[0,1,4,5,7,8,11,0,2,3],"ac":[0,144,438,498,755,846,1140,1200,1457,1547],"d":[0,1,4,5,7,8,11,0,2,3],"dc":[0,144,438,498,755,846,1140,1200,1457,1547],"g":4,"q":1,"r":["F#","B"],"f":"awj_ara_alshawwa"},{"n":"Awshar","k":[0,1,3,5,6,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,144,347,551,642,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,551,642,846,1049],"g":3,"q":1,"r":["C#","D#","E","F#","G#","B"],"f":"segah_alhilu"},{"n":"Baba Tahir","k":[0,2,3,5,7,8,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,702,792,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"bayyat"},{"n":"Banjegah","k":[0,2,4,5,7,9,10],"a":[0,2,4,5,7,9,10],"ac":[0,204,354,498,702,906,996],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":5,"q":0,"r":["C","D","D#","E","F","G","A","A#","B"],"f":"rast"},{"n":"Bayati S","k":[0,2,3,5,7,8,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,702,762,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,762,996],"g":4,"q":0,"r":["C","D","E","F","G","A","A#"],"f":"bayyat"},{"n":"Besendidah","k":[0,2,3,4,5,6,7,9,10,11],"a":[0,2,3,6,7,9,10],"ac":[0,204,294,612,702,906,996],"d":[0,2,4,5,7,9,11],"dc":[0,204,354,498,702,906,1056],"g":5,"q":0,"r":["C","D","F","G","A#"],"f":"nikriz"},{"n":"Bestenegar","k":[0,1,2,3,5,6,7,10,11],"a":[0,1,3,5,6,7,10,11,1,3],"ac":[0,144,347,498,642,755,1049,1140,1344,1547],"d":[0,1,3,5,6,7,10,11,1,2],"dc":[0,144,347,498,642,755,1049,1140,1344,1457],"g":3,"q":1,"r":["E","F#","B"],"f":"iraq"},{"n":"Bestenegar-A","k":[0,1,3,5,6,7,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,144,347,498,642,792,1049],"d":[0,1,3,5,6,7,10],"dc":[0,144,347,498,642,755,1049],"g":3,"q":1,"r":["C#","E","F#","G#","B"],"f":"iraq"},{"n":"Buselik-A","k":[0,2,3,5,7,8,10,11],"a":[0,2,3,5,7,8,11],"ac":[0,204,294,498,702,792,1110],"d":[0,2,3,5,7,8,10],"dc":[0,204,294,498,702,792,996],"g":5,"q":0,"r":["C#","D","E","F#","G","G#","A","B"],"f":"buselik_alhilu"},{"n":"Chahargah","k":[0,2,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,408,498,702,906,1056],"d":[0,2,4,5,7,9,10],"dc":[0,204,408,498,702,906,996],"g":1,"q":0,"r":["C","D","D#","E","F","G","A","A#"],"f":"chahargah"},{"n":"Chahargah S","k":[0,2,4,5,7,9,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,408,468,702,906,1056],"d":[0,2,4,5,7,9,11],"dc":[0,204,408,468,702,906,1056],"g":5,"q":0,"r":["C","C#","D#","F","G","G#","A#"],"f":"chahargah_alsabbagh"},{"n":"Dilk Huran","k":[0,1,2,3,5,6,8,10],"a":[0,1,3,5,6,8,10,0,1,2],"ac":[0,144,347,498,642,846,1049,1200,1344,1457],"d":[0,1,3,5,6,8,10,0,1,2],"dc":[0,144,347,498,642,846,1049,1200,1344,1457],"g":6,"q":1,"r":["C#","E","F#","G#","B"],"f":"iraq"},{"n":"Dilkeshidah","k":[0,2,3,5,7,8,9,10,11],"a":[0,2,3,5,7,9,11],"ac":[0,204,294,498,702,853,1110],"d":[0,2,3,5,7,8,10],"dc":[0,204,294,498,702,792,996],"g":5,"q":0,"r":["C","D","F","G","A"],"f":"buselik_alhilu"},{"n":"Dilnishin","k":[0,2,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,354,498,702,906,1056],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":5,"q":0,"r":["C","D","D#","E","F","G","A","A#","B"],"f":"rast"},{"n":"Farahfazza","k":[0,2,3,5,7,8,10,11],"a":[0,2,3,5,7,8,10],"ac":[0,204,294,498,702,792,996],"d":[0,2,3,5,7,8,11],"dc":[0,204,294,498,702,792,1110],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"buselik_alhilu"},{"n":"Farahnak-A","k":[0,1,3,5,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,144,347,551,755,846,1049],"d":[0,1,3,5,7,8,10],"dc":[0,144,347,551,755,846,1049],"g":3,"q":1,"r":["C#","D","E","F#","G#","A","B"],"f":"farahnak"},{"n":"Farahnak H","k":[0,1,3,4,5,6,7,8,9,10],"a":[0,1,3,5,8,9,10,0,1,3,4,6,9,10],"ac":[0,144,347,551,755,846,1049,1200,1344,1547,1698,1842,2046,2249],"d":[0,1,3,5,7,9,10,0,1,3,4,6,9,10],"dc":[0,144,347,551,702,846,1049,1200,1344,1547,1698,1842,2046,2249],"g":3,"q":1,"r":["C#","E","F#","G#","B"],"f":"farahnak"},{"n":"Hijaz Kar SA","k":[0,1,4,5,7,8,11],"a":[0,1,4,5,7,8,11],"ac":[0,114,408,498,702,816,1110],"d":[0,1,4,5,7,8,11],"dc":[0,114,408,498,702,816,1110],"g":5,"q":0,"r":["C","D","E","F","G","A","A#","B"],"f":"hijaz_kar"},{"n":"Hijaz Ush","k":[0,1,3,5,6,9,10],"a":[0,1,3,5,6,9,10],"ac":[0,90,294,498,588,906,996],"d":[0,1,3,5,6,9,10],"dc":[0,90,294,498,588,906,996],"g":7,"q":0,"r":["C#","D","D#","E","F#","G","G#","A","B"],"f":"kurd"},{"n":"Hisar-A","k":[0,2,3,6,7,8,11],"a":[0,2,3,6,7,8,11],"ac":[0,204,294,612,702,792,1110],"d":[0,2,3,6,7,8,11],"dc":[0,204,294,612,702,792,1110],"g":5,"q":0,"r":["C#","D","E","F#","G","G#","A","B"],"f":"no_jins"},{"n":"HjzKarKurd","k":[0,1,3,5,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,114,294,498,702,816,996],"d":[0,1,3,5,7,8,10],"dc":[0,114,294,498,702,816,996],"g":5,"q":0,"r":["C","C#","D","D#","E","F#","G","G#","A","B"],"f":"hijaz_kar_kurd"},{"n":"HjzKarKurd S","k":[0,1,3,5,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,114,264,498,702,762,966],"d":[0,1,3,5,7,8,10],"dc":[0,114,264,498,702,762,966],"g":5,"q":0,"r":["C","F","G","A#"],"f":"no_jins"},{"n":"Husayni","k":[0,2,3,5,7,8,9,10],"a":[0,2,3,5,7,9,10],"ac":[0,151,294,498,702,853,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"bayyat"},{"n":"Husayni Ush","k":[0,2,3,5,6,7,8,9,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,649,792,996],"d":[0,2,3,5,6,9,10],"dc":[0,151,294,498,588,906,996],"g":7,"q":0,"r":["D","E","G","A","B"],"f":"bayyat"},{"n":"Iraq","k":[0,1,3,5,6,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,144,347,498,642,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,498,642,846,1049],"g":6,"q":1,"r":["C#","D","D#","E","F#","G#","A","A#","B"],"f":"iraq"},{"n":"Iraq S","k":[0,1,3,5,6,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,144,347,498,642,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,498,642,846,1049],"g":3,"q":1,"r":["C#","D","D#","E","F#","G#","A","A#","B"],"f":"iraq"},{"n":"Janfaza","k":[0,2,3,5,7,8,9],"a":[0,2,3,5,7,8,9],"ac":[0,151,294,498,649,792,906],"d":[0,2,3,5,7,8,9],"dc":[0,151,294,498,649,792,906],"g":4,"q":0,"r":["C","D","E","F","G","A","B"],"f":"bayyat"},{"n":"Kuchek","k":[0,2,3,4,5,7,8,9,10],"a":[0,2,3,5,7,9,10],"ac":[0,151,294,498,702,853,996],"d":[0,2,3,4,7,8,10],"dc":[0,151,294,408,702,792,996],"g":4,"q":0,"r":["C","D","E","F","G","A"],"f":"bayyat"},{"n":"Kurd","k":[0,1,3,5,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,90,294,498,702,792,996],"d":[0,1,3,5,7,8,10],"dc":[0,90,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","D#","E","F#","G","G#","A","A#","B"],"f":"kurd"},{"n":"Kurdan","k":[0,2,3,5,7,8,9,10],"a":[0,2,3,5,7,9,10],"ac":[0,151,294,498,702,853,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"bayyat"},{"n":"Lami","k":[0,1,3,5,6,8,10],"a":[0,1,3,5,6,8,10],"ac":[0,90,294,498,612,792,996],"d":[0,1,3,5,6,8,10],"dc":[0,90,294,498,612,792,996],"g":4,"q":0,"r":["C#","D","D#","E","F#","G","G#","A","A#","B"],"f":"kurd"},{"n":"Mahur-A","k":[0,2,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,354,498,702,906,1110],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":5,"q":0,"r":["C","D","D#","F","G","A","A#"],"f":"rast"},{"n":"Majlis Afruz","k":[0,2,4,5,7,9,10],"a":[0,2,4,5,7,9,10],"ac":[0,204,354,498,702,853,996],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,853,996],"g":5,"q":0,"r":["C","D","D#","E","F","F#","G","A","A#","B"],"f":"rast"},{"n":"Mayeh","k":[0,1,3,5,6,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,144,347,551,702,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,551,642,846,1049],"g":3,"q":1,"r":["C#","D#","E","F#","G#","B"],"f":"mayeh"},{"n":"Muhayyar","k":[0,2,3,5,7,9,10],"a":[0,2,3,5,7,9,10],"ac":[0,151,294,498,702,853,996],"d":[0,2,3,5,7,9,10],"dc":[0,151,294,498,702,853,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","A#","B"],"f":"bayyat"},{"n":"Muhayyar K","k":[0,1,2,3,5,7,8,9,10],"a":[0,2,3,5,7,9,10],"ac":[0,151,294,498,702,853,996],"d":[0,1,3,5,7,8,10],"dc":[0,90,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F#","G","A","B"],"f":"bayyat"},{"n":"Nahaw Kabir","k":[0,2,3,5,7,8,9,11],"a":[0,2,3,5,7,8,11],"ac":[0,204,294,498,702,816,1110],"d":[0,2,3,5,7,9,11],"dc":[0,204,294,498,702,906,1110],"g":5,"q":0,"r":["C","E","F","G","A","B"],"f":"nahawand"},{"n":"Nahaw Mur-A","k":[0,2,3,5,6,7,8,9,10,11],"a":[0,2,3,5,6,9,10],"ac":[0,204,294,498,649,906,996],"d":[0,2,3,5,7,8,11],"dc":[0,204,294,498,702,816,1110],"g":4,"q":0,"r":["C","F","G"],"f":"nahawand"},{"n":"Nahaw S","k":[0,2,3,5,7,8,11],"a":[0,2,3,5,7,8,11],"ac":[0,204,264,498,702,816,1110],"d":[0,2,3,5,7,8,11],"dc":[0,204,264,498,702,816,1110],"g":5,"q":0,"r":["C","F","G","A#"],"f":"nahawand_alsabbagh"},{"n":"NawaAthar SA","k":[0,2,3,6,7,8,11],"a":[0,2,3,6,7,8,11],"ac":[0,204,294,649,702,816,1110],"d":[0,2,3,6,7,8,11],"dc":[0,204,294,649,702,816,1110],"g":5,"q":0,"r":["C","F","G"],"f":"nikriz_alsabbagh"},{"n":"Nayruz","k":[0,2,4,5,7,8,10],"a":[0,2,4,5,7,8,10],"ac":[0,204,354,498,702,853,996],"d":[0,2,4,5,7,8,10],"dc":[0,204,354,498,702,853,996],"g":5,"q":0,"r":["C","D","D#","E","F","F#","G","A","A#","B"],"f":"rast"},{"n":"Naz","k":[0,2,4,5,6,7,9,10],"a":[0,2,4,5,6,9,10],"ac":[0,204,354,498,612,906,996],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":6,"q":0,"r":["C","D","D#","F","G","A#"],"f":"rast"},{"n":"Nikriz S","k":[0,2,3,6,7,9,10],"a":[0,2,3,6,7,9,10],"ac":[0,204,294,649,702,906,966],"d":[0,2,3,6,7,9,10],"dc":[0,204,294,649,702,906,966],"g":5,"q":0,"r":["C","D","F","G","A#"],"f":"nikriz_alsabbagh"},{"n":"Nishabur","k":[0,1,2,3,5,6,7,8,10,11],"a":[0,2,3,5,7,8,10,11,1],"ac":[0,257,347,551,702,846,1049,1140,1344],"d":[0,2,3,5,6,8,10,11,1],"dc":[0,257,347,551,642,846,1049,1140,1344],"g":3,"q":1,"r":["D","E","F#","A","B"],"f":"no_jins"},{"n":"Nishaburek-A","k":[0,2,4,5,7,9,10],"a":[0,2,4,5,7,9,10],"ac":[0,204,354,498,702,853,996],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,853,996],"g":4,"q":0,"r":["C","D","D#","E","F","F#","G","A","A#","B"],"f":"rast"},{"n":"Nuhuft-A","k":[0,2,3,5,6,7,8,9,10],"a":[0,2,3,5,7,9,10,0],"ac":[0,151,294,498,702,906,996,1200],"d":[0,2,3,5,6,8,10,0],"dc":[0,151,294,498,649,792,996,1200],"g":4,"q":0,"r":["C","D","E","F","G","A","B"],"f":"bayyat"},{"n":"Qarjaghar","k":[0,2,3,5,6,9,10],"a":[0,2,3,5,6,9,10],"ac":[0,151,294,498,612,906,996],"d":[0,2,3,5,6,9,10],"dc":[0,151,294,498,612,906,996],"g":4,"q":0,"r":["C","D","G","A"],"f":"bayyat"},{"n":"Rahat Arwah","k":[0,1,3,4,7,8,10],"a":[0,1,3,4,7,8,10],"ac":[0,144,347,438,755,846,1049],"d":[0,1,3,4,7,8,10],"dc":[0,144,347,438,755,846,1049],"g":6,"q":1,"r":["C#","E","F#","G#","B"],"f":"rahat_alarwah"},{"n":"Rast S","k":[0,2,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,354,498,702,906,1056],"d":[0,2,4,5,7,9,10],"dc":[0,204,354,498,702,906,966],"g":5,"q":0,"r":["C","D","D#","F","G","G#","A#"],"f":"rast"},{"n":"Rawnaq Nama","k":[0,1,4,5,6,7,8,10,11],"a":[0,1,4,5,7,8,10,11,1,4,5],"ac":[0,144,438,498,755,846,1049,1140,1344,1638,1698],"d":[0,1,4,5,6,8,10,11,1,4,5],"dc":[0,144,438,498,642,846,1049,1140,1344,1638,1698],"g":4,"q":1,"r":["C#","E","F#","A","B"],"f":"awj_ara_alshawwa"},{"n":"Saba K","k":[0,1,2,3,4,5,7,8,10],"a":[0,2,3,4,7,8,10],"ac":[0,151,294,408,702,792,996],"d":[0,1,3,5,7,8,10],"dc":[0,90,294,498,702,792,996],"g":5,"q":0,"r":["C","D","E","G","A"],"f":"saba"},{"n":"Saba S","k":[0,2,3,4,7,8,10],"a":[0,2,3,4,7,8,10],"ac":[0,151,294,445,702,762,996],"d":[0,2,3,4,7,8,10],"dc":[0,151,294,445,702,762,996],"g":5,"q":0,"r":["C","D","E","G","A"],"f":"saba_alsabbagh"},{"n":"Saba Zamzam","k":[0,1,3,4,7,8,10],"a":[0,1,3,4,7,8,10],"ac":[0,90,294,445,702,792,996],"d":[0,1,3,4,7,8,10],"dc":[0,90,294,445,702,792,996],"g":5,"q":0,"r":["C","C#","D","E","F#","G","A","B"],"f":"no_jins"},{"n":"Safa","k":[0,2,3,4,7,8,10],"a":[0,2,3,4,7,8,10],"ac":[0,151,294,408,702,792,996],"d":[0,2,3,4,7,8,10],"dc":[0,151,294,408,702,792,996],"g":5,"q":0,"r":["C","D","E","F","G","A"],"f":"saba"},{"n":"Segah","k":[0,1,3,5,6,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,144,347,551,702,846,1049],"d":[0,1,3,5,6,8,10],"dc":[0,144,347,551,642,846,1049],"g":3,"q":1,"r":["C#","D#","E","F#","G#","B"],"f":"segah_alhilu"},{"n":"Segah S","k":[0,1,3,5,7,8,10],"a":[0,1,3,5,7,8,10],"ac":[0,144,347,551,702,846,1049],"d":[0,1,3,5,7,8,10],"dc":[0,144,347,551,702,846,1049],"g":3,"q":1,"r":["C#","D","D#","E","F#","G#","B"],"f":"segah_alhilu"},{"n":"Shahnaz-A","k":[0,1,4,5,7,8,11],"a":[0,1,4,5,7,8,11],"ac":[0,90,408,498,702,792,1110],"d":[0,1,4,5,7,8,11],"dc":[0,90,408,498,702,792,1110],"g":5,"q":0,"r":["C#","D","F#","A"],"f":"hijaz"},{"n":"Shahnaz K","k":[0,1,3,4,5,7,8,10,11],"a":[0,1,4,5,7,8,11],"ac":[0,90,408,498,702,792,1110],"d":[0,1,3,5,7,8,10],"dc":[0,90,294,498,702,792,996],"g":4,"q":0,"r":["C#","D","F#","A"],"f":"hijaz"},{"n":"Shahr Naz","k":[0,2,3,5,7,8,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,649,792,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,649,792,996],"g":7,"q":0,"r":["C","C#","D","E","F","F#","G","G#","A","B"],"f":"bayyat"},{"n":"ShatAraban-A","k":[0,1,4,5,7,8,11],"a":[0,1,4,5,7,8,11],"ac":[0,114,408,498,702,792,1110],"d":[0,1,4,5,7,8,11],"dc":[0,114,408,498,702,792,1110],"g":5,"q":0,"r":["C","E","G","B"],"f":"hijaz"},{"n":"Shawq Afza-A","k":[0,2,4,5,7,8,11],"a":[0,2,4,5,7,8,11],"ac":[0,204,408,498,702,853,1110],"d":[0,2,4,5,7,8,11],"dc":[0,204,408,498,702,853,1110],"g":5,"q":0,"r":["C","D","D#","F","G","G#","A","A#"],"f":"ajam_ushayran"},{"n":"Sult Yegah","k":[0,2,3,5,7,8,11],"a":[0,2,3,5,7,8,11],"ac":[0,204,294,498,702,792,1110],"d":[0,2,3,5,7,8,11],"dc":[0,204,294,498,702,792,1110],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"buselik_alhilu"},{"n":"Suzdalara-A","k":[0,2,3,4,5,7,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,408,498,702,906,1056],"d":[0,2,3,5,7,9,10],"dc":[0,204,354,498,702,906,996],"g":5,"q":0,"r":["C","D","D#","E","F","G","A","A#"],"f":"ajam_ushayran"},{"n":"Tarz Jadid","k":[0,2,4,5,7,9,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,408,498,702,906,1110],"d":[0,2,4,5,7,9,11],"dc":[0,204,408,498,702,906,1110],"g":5,"q":0,"r":["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"],"f":"ajam_ushayran"},{"n":"Tarznwin-A","k":[0,1,3,5,6,9,10],"a":[0,1,3,5,6,9,10],"ac":[0,114,294,498,649,906,996],"d":[0,1,3,5,6,9,10],"dc":[0,114,294,498,649,906,996],"g":4,"q":0,"r":["C","D","G","A"],"f":"kurd"},{"n":"Ushshaq","k":[0,2,3,5,7,8,10],"a":[0,2,3,5,7,8,10],"ac":[0,151,294,498,702,792,996],"d":[0,2,3,5,7,8,10],"dc":[0,151,294,498,702,792,996],"g":4,"q":0,"r":["C","C#","D","E","F","F#","G","A","B"],"f":"bayyat"},{"n":"Yegah-A","k":[0,2,4,5,7,8,9,10,11],"a":[0,2,4,5,7,9,11],"ac":[0,204,354,498,702,906,1056],"d":[0,2,4,5,7,8,10],"dc":[0,204,354,498,702,853,996],"g":5,"q":0,"r":["C","D","D#","E","F","G","A","A#","B"],"f":"yegah"},{"n":"Zang Zanj S","k":[0,1,4,5,7,9,10],"a":[0,1,4,5,7,9,10],"ac":[0,114,408,498,702,906,966],"d":[0,1,4,5,7,9,10],"dc":[0,114,408,498,702,906,966],"g":4,"q":0,"r":["C","F","G","A#"],"f":"hijaz"}];
const KEYNAMES = 'C C# D D# E F F# G G# A A# B'.split(' ');
const MAQAM_SLOTS = KEYS106.map((e, i) => e.a ? i : -1).filter(i => i >= 0);
const _sc = [];
function SC(i) {
  if (_sc[i]) return _sc[i];
  const e = KEYS106[i], m = !!e.a;
  const ascC = m ? e.ac : e.k.map(k => k * 100), descC = m ? e.dc : e.k.map(k => k * 100);
  const unwrap = (K, C) => K.map((k, j) => k + 12 * Math.round((C[j] - k * 100) / 1200));   // keys past the octave (2-octave maqamat)
  const ascK = m ? unwrap(e.a, ascC) : e.k, descK = m ? unwrap(e.d, descC) : e.k;
  const n1 = ascC.filter(c => c < 1200).length;           // degrees per octave
  let fi;
  if (m && e.g > 1) fi = e.g - 1;                           // ghammaz (upper anchor)
  else { fi = 0; let best = 1e9; for (let j = 1; j < n1; j++) { const dd = Math.abs(ascC[j] - 700); if (dd < best) { best = dd; fi = j; } } }
  let th = Math.min(2, n1 - 1), bt = 1e9; for (let j = 1; j < n1; j++) { const dd = Math.abs(ascC[j] - 350); if (dd < bt) { bt = dd; th = j; } }
  if (th === fi) th = Math.max(1, fi - 1);
  return (_sc[i] = { name: e.n, maqam: m, n1, fi, th, ascK, descK, ascC, descC, qt: !!e.q, roots: new Set(e.r || []) });
}
function ladder(arr, n1, per, d) { let o = 0; while (d >= arr.length) { d -= n1; o += per; } while (d < 0) { d += n1; o -= per; } return arr[d] + o; }
function homeTonic(P) { return P.root * 100 - (SC(P.scale).qt ? 50 : 0); }   // cents above C; quarter-tone tonic maqamat sit 50 c below the key
function tuned(sc, absT) {
  const S = SC(sc); if (!S.maqam) return false;
  const kr = Math.round(absT / 100), key = ((kr % 12) + 12) % 12, qt = Math.abs(absT - kr * 100) >= 25;
  return S.roots.has(KEYNAMES[key]) && S.qt === qt;
}
// absolute cents above C of degree deg of scale sc on tonic absT; Allami cents when the pair has data, else 12-TET keys
function pitchCentsAbs(sc, deg, desc, absT) {
  const S = SC(sc);
  if (tuned(sc, absT)) return absT + ladder(desc ? S.descC : S.ascC, S.n1, 1200, deg);
  return Math.round(absT / 100) * 100 + 100 * ladder(desc ? S.descK : S.ascK, S.n1, 12, deg);
}

// ---- INTIQAL (modulation), Al-Shawwa 1946 rules after DiArMaqAr modulate.ts; targets = every maqam in the Keys table ----
const SHAWWA24 = 'nqhqnqhnqhnqhqnqhnqhnqhq';
function cls24(absStep) { return SHAWWA24[(((absStep - 14) % 24) + 24) % 24]; } // absStep: 50-cent steps above C
const _tg = {};
function intiqalTargets(P) {
  const S = SC(P.scale), key = P.scale + ':' + P.root;
  if (_tg[key]) return _tg[key];
  const out = [];
  if (!S.maqam || S.n1 < 6) return (_tg[key] = out);
  const C = S.ascC, steps = C.map(c => Math.round(c / 50)), base = Math.round(homeTonic(P) / 50);
  const abs = i => base + steps[i];
  const tonics = [];
  if (cls24(abs(0)) !== 'q') tonics.push({ deg: 1, T: 0, rule: 1 });
  for (const i of [3, 4]) if (cls24(abs(i)) !== 'q') tonics.push({ deg: i + 1, T: C[i], rule: 4 });
  const thirdOk = cls24(abs(2)) === 'n'; let nisfOk = false;
  if (thirdOk) tonics.push({ deg: 3, T: C[2], rule: 2 });
  else for (let p = steps[2]; p >= steps[0]; p--) if (cls24(base + p) === 'h') {
    if (p - steps[0] === 6 && p - steps[1] === 2) { nisfOk = true; tonics.push({ deg: 3, T: p * 50, rule: 3 }); }
    break;
  }
  if (!thirdOk && !nisfOk && cls24(abs(5)) === 'n' && (steps[5] === 16 || steps[5] === 17)) tonics.push({ deg: 6, T: C[5], rule: 5 });
  if (cls24(abs(5)) === 'h') tonics.push({ deg: 6, T: C[5], rule: 6 });
  { const d5 = S.descC[5], ds = Math.round(d5 / 50); if (d5 !== C[5] && cls24(base + ds) === 'h' && !tonics.some(t => t.rule === 6 && t.T === d5)) tonics.push({ deg: 6, T: d5, rule: 6, desc: true }); }
  for (const t of tonics) for (const sc of MAQAM_SLOTS) {
    if (t.T === 0 && sc === P.scale) continue;
    out.push({ deg: t.deg, T: t.T, rule: t.rule, sc, desc: !!t.desc });
  }
  return (_tg[key] = out);
}

function pSlot(seed, i, bar, per) {
  const ep = per ? ((bar + i * 3) / per | 0) : 0;
  return xor32((seed ^ Math.imul(i + 1, 0x9E3779B9) ^ Math.imul(ep + 1, 0x85EBCA6B)) >>> 0) & 255;
}
const PN = -128;   // no note (degrees can be negative now: Range reaches below the tonic)
function pReflect(d, lo, hi) {
  const span = hi - lo + 1; let x = d - lo;
  if (x < 0) x = -x;
  if (x >= span) x = 2 * (span - 1) - x;
  return Math.max(0, Math.min(span - 1, x)) + lo;
}
function pSnapChord(d, lo, hi, N, th, fi) {
  for (let k = 0; k <= 3; k++) {
    for (const c of [d - k, d + k]) {
      const m = ((c % N) + N) % N;
      if (c >= lo && c <= hi && (m === 0 || m === th || m === fi)) return c;
    }
  }
  return pReflect(d, lo, hi);
}
function pSnapAnchor(d, lo, hi, N, fi) {   // nearest tonic or ghammaz (any octave) inside the range
  for (let k = 0; k <= N; k++) for (const c of [d - k, d + k]) {
    const m = ((c % N) + N) % N;
    if (c >= lo && c <= hi && (m === 0 || m === fi)) return c;
  }
  return 0;
}
function inSet(c, N, set) { return set.has(((c % N) + N) % N); }
function pSnapSet(d, lo, hi, N, set) {            // nearest degree whose scale-class is in the chord set
  for (let k = 0; k <= N; k++) for (const c of [d - k, d + k]) if (c >= lo && c <= hi && inSet(c, N, set)) return c;
  return pReflect(d, lo, hi);
}
function progRoot(seed, N, idx) {                 // diatonic progression root (scale degree); idx 0 = the home (I) chord
  if (idx <= 0) return 0;
  const h = stepHash(seed ^ 0xC40D, idx);
  const pool = [0, 3, 3, 4, 4, 5, 5, 1, 2, 6];    // favour I, IV, V, vi; some ii, iii, vii
  return pool[h % pool.length] % N;
}
// Gravity pull: bipolar; moves a note toward the top (g > 0) or bottom (g < 0) of the range by |g| x the step's
// rhythm weight (0..255): cell heads and strong steps move most, weak steps stay near where the melody put them.
function pPull(d, g, w, lo, hi) {
  if (!g) return d;
  const tgt = g > 0 ? hi : lo;
  return d + Math.trunc((tgt - d) * Math.abs(g) * w / 255000);
}
// ---- chord progression Turing machine (Western only): a looping ring of chord-root slots that mutates by the Lock knob ----
let _chordRing = [], _chordRingBar = -1, _chordKey = '';
function pickRoot(seed, N, idx, dimDegs, gDim) {
  let r = progRoot(seed, N, idx);
  if (idx > 0 && dimDegs.length && (stepHash(seed ^ 0xD111, idx) % 1000) < gDim) r = dimDegs[stepHash(seed ^ 0xD112, idx) % dimDegs.length];
  return r;
}
// returns tak/dum/clap degrees (PN = none); degree 0 = tonic, negative = below; Dum and Tak share one register
function evalPitch(P, dyn, dumHits, takHits, clap, heads, len, bar, dumW, takW) {
  const seed = P.seed;
  const SCI = SC(P.scale), N = SCI.n1, FI = SCI.fi, TH = SCI.th;
  const span = 1 + ((P.range * 2 * N / 1000) | 0);
  const lo = -(span >> 1), hi = lo + span - 1;          // Range = width around the tonic, both ways
  const rm = P.rangemode | 0;
  const dumLo = lo, dumHi = rm === 1 ? 0 : hi;           // mode 2: Düm keeps to the lower half (tonic and below)
  const takLo = rm === 1 ? 0 : lo, takHi = hi;           //         Tak keeps to the upper half (tonic and above)
  const maxW = rm === 2 ? Math.max(1, 1 + (P.range * 6 / 1000 | 0)) : 3;   // mode 3: Range sets the biggest step
  const g = P.grav;                                     // -1000 .. 1000
  const dir = P.gravdir | 0, gmag = Math.abs(g), denom = 2000 * (len - 1 || 1);
  // Direction: a per-bar sweep up (dir +1) or down (dir -1); |Gravity| = how far it travels across the bar
  const pContour = (d, s) => pReflect(d + Math.trunc(dir * gmag * span * (2 * s - (len - 1)) / denom), lo, hi);
  let per = 0;   // v40: Evolve is a mutation amount, not a re-roll timer
  if (P.motif === 2 && dyn > 0) { const dp = Math.max(1, 8 - ((dyn * 7 / 100) | 0)); per = per ? Math.min(per, dp) : dp; }
  const evoEp = per ? (bar / per | 0) : 0;
  const motif = [];
  for (let i = 0; i < 8; i++) motif.push(i === 0 ? 0 : pReflect(lo + (((i - 1) * (span - 1) / 6) | 0) + ((pSlot(seed, i, bar, per) % 5) - 2), lo, hi));
  const tak = new Array(len).fill(PN), dum = new Array(len).fill(PN), takIsChord = new Array(len).fill(false);
  // ---- Western chord layer: a diatonic progression drives the pillars; maqam scales keep their own pillars + Intiqal ----
  const westCh = P.chordOn && !SCI.maqam && N >= 5;
  const bluesCh = westCh && /pent|blues/i.test(SCI.name);   // chord tones go chromatic dominant-7th on these scales
  const NSEG = westCh ? Math.max(1, Math.min(4, len >> 2)) : 1;      // up to 4 chords across the sequence (one per ~4 steps)
  const segOf = s => westCh ? Math.min(NSEG - 1, (s * NSEG / len) | 0) : 0;
  const ext7 = P.evolve > 300, ext9 = P.evolve > 650;                          // Evolve folds in the 7th, then the 9th
  const semiOf = SCI.ascK;
  const fifthSemi = r => semiOf[(r + 4) % N] + 12 * Math.floor((r + 4) / N) - semiOf[r];
  const dimDegs = []; if (westCh) for (let r = 0; r < N; r++) if (fifthSemi(r) === 6) dimDegs.push(r);
  const gDim = Math.abs(g);
  const RINGLEN = 8;
  if (westCh) {
    const key = seed + ':' + N + ':' + RINGLEN;
    if (_chordKey !== key || bar < _chordRingBar || _chordRing.length !== RINGLEN) {   // (re)seed on new seed/scale or a restart to an earlier bar
      _chordRing = []; for (let i = 0; i < RINGLEN; i++) _chordRing.push(i === 0 ? 0 : pickRoot(seed, N, i, dimDegs, gDim));
      _chordKey = key; _chordRingBar = -1;
    }
    if (bar !== _chordRingBar) {                                                      // advance the ring once per bar; Lock = chance a slot survives
      _chordRingBar = bar;
      const changeP = 100 - Math.max(0, Math.min(100, P.lock | 0));
      for (let q = 0; q < NSEG; q++) { const pos = bar * NSEG + q, idx = pos % RINGLEN;
        if (pos > 0 && (stepHash(seed ^ 0x7017, pos) % 100) < changeP) _chordRing[idx] = pickRoot(seed ^ 0xB1, N, pos, dimDegs, gDim); }
    }
  }
  const segRoot = [], segSet = [], segDim = [];
  for (let q = 0; q < NSEG; q++) {
    const pos = bar * NSEG + q, r = westCh ? _chordRing[pos % RINGLEN] : 0;
    const t = [r, (r + 2) % N, (r + 4) % N]; if (ext7) t.push((r + 6) % N); if (ext9) t.push((r + 8) % N);
    segRoot.push(r); segSet.push(new Set(t)); segDim.push(dimDegs.indexOf(r) >= 0);
  }
  let prevT = motif[0], prevD = 0, n = 0;
  for (let s = 0; s < len; s++) {
    const strong = heads.has(s);
    const inst = 1000 - P.stab;                                              // instability
    const stabCv = (P.stab * P.stab / 1000) | 0;                             // convex: low stays low
    const chordT = 1000 - ((inst * inst / 1000) | 0);                        // concave: high locks to chord tones
    const mp = Math.min(1000, (stabCv * 6 / 10 | 0) + (strong ? 150 : 0));   // motif chance
    if (dumHits[s]) {
      const h = stepHash(seed ^ 0xD00D, s + 64 * evoEp);
      let d;
      const root = segRoot[segOf(s)];
      if (strong || (h % 1000) < mp) d = westCh ? root : 0;
      else d = ((h >>> 10) % 1000 < P.stab) ? prevD : (westCh ? root : (prevD === 0 ? FI : 0));
      prevD = d;
      const dd = dir ? pContour(d, s) : pPull(d, g, dumW[s], dumLo, dumHi);
      dum[s] = westCh ? pSnapSet(dd, dumLo, dumHi, N, new Set([root])) : pSnapAnchor(dd, dumLo, dumHi, N, FI);
    }
    if (takHits[s]) {
      const h = stepHash(seed ^ 0x7A4B, s + 64 * evoEp);
      let d;
      const seg = segOf(s), cset = segSet[seg], croot = segRoot[seg];
      if ((h % 1000) < mp) {
        takIsChord[s] = true;
        d = westCh ? (strong ? croot : [...cset][(h >>> 18) % cset.size]) : (P.motif === 1 ? (strong ? 0 : ((n & 1) ? FI : 0)) : motif[n & 7]);
        d = pReflect(d, takLo, takHi);
      } else if (((h >>> 10) % 1000) < chordT) {
        takIsChord[s] = true;
        d = westCh ? pSnapSet(prevT + (((h >>> 15) % 3) - 1), takLo, takHi, N, cset)
                   : pSnapChord(prevT + (((h >>> 15) % 3) - 1), takLo, takHi, N, TH, FI);   // nudge to a neighbouring pillar
      } else {
        let step = ((h >>> 20) % (2 * maxW + 1)) - maxW; if (step === 0) step = 1;
        if (inst > 600 && ((h >>> 5) & 3) === 0) step *= 2;
        if (inst > 850 && ((h >>> 7) & 3) === 0) step *= 2;   // very unstable: wild leaps
        d = pReflect(prevT + step, lo, hi);
      }
      prevT = d; n++;
      tak[s] = pReflect(dir ? pContour(d, s) : pPull(d, g, takW[s], takLo, takHi), takLo, takHi);
    }
  }
  // ---- EVOLVE: genetic-style mutation of the Dum/Tak genome (clap shadows Tak, so all three drift together) ----
  if (P.evolve > 0 && bar > 0) {
    const gens = P.evomode === 2 ? 1 : Math.min(bar, 512);
    const base = { tak: tak.slice(), dum: dum.slice() };
    const mutate = (g0, salt, gen, k) => {          // one offspring: each note mutates with chance Evolve/2 (per mille)
      const out = { tak: g0.tak.slice(), dum: g0.dum.slice() };
      let prev = PN;
      for (let s = 0; s < len; s++) {
        if (out.tak[s] !== PN) {
          const h = stepHash(seed ^ salt ^ Math.imul(k + 1, 0x9E37), s + 64 * gen);
          if ((h % 1000) < (P.evolve >> 1)) {
            const inst = 1000 - P.stab;
            let st = ((h >>> 10) % 10) < 7 ? 1 : (((h >>> 10) % 10) < 9 ? 2 : 3);      // mostly stepwise, like a chain
            if (inst > 600 && ((h >>> 22) & 1)) st += 1;                               // unstable: bigger mutation steps
            if ((h >>> 20) & 1) st = -st;
            const ref = prev !== PN ? prev : out.tak[s];
            let nd = ((h >>> 24) & 3) === 0 ? ref + st : out.tak[s] + st;              // 1 in 4 follows the previous note
            out.tak[s] = (P.stab > 600 && ((h >>> 26) % 1000) < P.stab) ? pSnapChord(nd, lo, hi, N, TH, FI) : pReflect(nd, lo, hi);  // stable: mutation snaps to a chord tone
          }
          prev = out.tak[s];
        }
        if (out.dum[s] !== PN) {
          const h = stepHash(seed ^ salt ^ 0xD0 ^ Math.imul(k + 1, 0x9E37), s + 64 * gen);
          if ((h % 1000) < (P.evolve >> 2)) out.dum[s] = pSnapAnchor(out.dum[s] + (((h >>> 12) & 1) ? 1 : -1) * (1 + ((h >>> 16) % 3)), lo, hi, N, FI);
        }
      }
      return out;
    };
    const fit = (gn, ref) => {                       // smooth, anchored, close to the previous generation
      let f = 0, p = PN;
      for (let s = 0; s < len; s++) if (gn.tak[s] !== PN) {
        if (p !== PN) { const j = Math.abs(gn.tak[s] - p); f -= j > 2 ? 6 * j : 2 * j; }
        const m = (((gn.tak[s] % N) + N) % N); if (m === 0 || m === TH || m === FI) f += 2;
        if (ref.tak[s] !== PN) f -= Math.abs(gn.tak[s] - ref.tak[s]);
        p = gn.tak[s];
      }
      return f;
    };
    let cur = base;
    for (let gen = 1; gen <= gens; gen++) {
      const gg = P.evomode === 2 ? bar : gen;       // mode 3: fresh mutation each bar from the seed, never accumulates
      if (P.evomode === 1) {
        let best = null, bf = -1e9;
        for (let k = 0; k < 6; k++) { const c = mutate(cur, 0xE701, gg, k); const f = fit(c, cur) + (stepHash(seed ^ 0xE702, gg * 6 + k) % 3); if (f > bf) { bf = f; best = c; } }
        cur = best;
      } else cur = mutate(cur, 0xE700, gg, 0);
    }
    for (let s = 0; s < len; s++) { if (tak[s] !== PN) tak[s] = cur.tak[s]; if (dum[s] !== PN) dum[s] = cur.dum[s]; }
  }
  // ---- phrases: clap steps end phrases; no clap -> sequence end ----
  let nPhr = 0; const phrEnds = []; let phrLists = [];
  if (P.phrase > 0) {
    const ends = [];
    for (let s = 0; s < len; s++) if (clap && clap[s]) ends.push(s);
    if (!ends.length || ends[ends.length - 1] < len - 1) ends.push(len - 1);
    const phr = []; let from = 0;
    for (const e of ends) { const L = []; for (let s = from; s <= e; s++) if (tak[s] !== PN) L.push(s); if (L.length) phr.push(L); from = e + 1; }
    if (P.phrase === 2 && phr.length === 1 && phr[0].length >= 2) { const L = phr[0], h = L.length >> 1; phr.length = 0; phr.push(L.slice(0, h), L.slice(h)); }
    if (P.phrase === 2) {
      for (let k = 0; k + 1 < phr.length; k += 2) {
        const call = phr[k], echo = phr[k + 1];
        const h = stepHash(seed ^ 0xEC40, k + 64 * evoEp);
        const shift = ((h >>> 8) % 1000) < ((1000 - P.stab) >> 1) ? ((((h >>> 20) & 1) ? 1 : -1)) : 0;
        let inJin = true; for (const st of call) if (tak[st] < 0 || tak[st] > 3) inJin = false;
        let eLo = lo, eHi = hi;
        if (inJin) { eLo = Math.max(lo, 0); eHi = Math.min(hi, 3); }
        for (let j = 0; j < echo.length; j++) { let v = pReflect(tak[call[j % call.length]] + shift, eLo, eHi); if (westCh) v = pSnapSet(v, eLo, eHi, N, segSet[segOf(echo[j])]); tak[echo[j]] = v; }   // echo re-harmonised to the current chord
      }
    }
    for (let k = 0; k < phr.length; k++) {
      const last = phr[k][phr[k].length - 1];
      let anc = 0;   // final phrase = tonic/home; others follow the chord root (Western) or Gravity (maqam)
      if (k !== phr.length - 1) {
        if (westCh) { anc = segRoot[segOf(last)]; tak[last] = pReflect(anc, lo, hi); continue; }
        const hA = stepHash(seed ^ 0xA9C0, k + 64 * evoEp) % 1000;
        if (dir > 0) anc = FI <= hi ? FI : 0;
        else if (dir < 0) anc = FI - N >= lo ? FI - N : 0;
        else if (g > 0 && hA < g) anc = FI <= hi ? FI : 0;
        else if (g < 0 && hA < -g) anc = FI - N >= lo ? FI - N : 0;
      }
      tak[last] = anc;
    }
    nPhr = phr.length; for (const L of phr) phrEnds.push(L[L.length - 1]); phrLists = phr;
  }
  // ---- intiqal: phrases after the first may play in a target tonic/maqam; the final note returns home ----
  const tmap = new Array(len).fill(null), cmap = new Array(len).fill(null); let modInfo = [];
  if (P.intiqal > 0 && P.phrase > 0 && P.follow === 0 && SCI.maqam && phrLists.length >= 2) {
    const targets = intiqalTargets(P);
    if (targets.length) for (let k = 1; k < phrLists.length; k++) {
      const h = stepHash(seed ^ 0x1A7C, k + 64 * evoEp);
      if ((h % 1000) >= P.intiqal) continue;
      const tg = targets[(h >>> 10) % targets.length];
      const sc = tg.sc;
      const T = tg.T > 600 ? tg.T - 1200 : tg.T;
      for (const st of phrLists[k]) tmap[st] = { sc, T };
      modInfo.push({ phrase: k + 1, deg: tg.deg, rule: tg.rule, scale: sc, desc: tg.desc, tuned: tuned(sc, homeTonic(P) + T) });
    }
    // final cadence returns home
    if (phrLists.length) { const L = phrLists[phrLists.length - 1]; tmap[L[L.length - 1]] = null; }
  }
  // ---- clap voice: shadow of the Tak line, one hit behind, octave up; final clap = root ----
  const clp = new Array(len).fill(PN);
  const takSteps = []; for (let s = 0; s < len; s++) if (tak[s] !== PN) takSteps.push(s);
  let lastClap = -1; for (let s = 0; s < len; s++) if (clap && clap[s]) lastClap = s;
  for (let s = 0; s < len; s++) {
    if (!(clap && clap[s])) continue;
    let idx = 0; while (idx < takSteps.length && takSteps[idx] <= s) idx++;
    if (s === lastClap || idx === 0) { clp[s] = 0; continue; }
    clp[s] = tak[takSteps[idx >= 2 ? idx - 2 : idx - 1]];
    cmap[s] = tmap[takSteps[idx >= 2 ? idx - 2 : idx - 1]];
  }
  // descending motion: a Tak note lower than the note before it uses the descending form of its scale (where the maqam has one)
  const tdesc = new Array(len).fill(false), cdesc = new Array(len).fill(false);
  { let prevDeg = PN; for (let s = 0; s < len; s++) if (tak[s] !== PN) { tdesc[s] = prevDeg !== PN && tak[s] < prevDeg; prevDeg = tak[s]; } }
  for (let s = 0; s < len; s++) if (clp[s] !== PN) { let b = -1; for (let q = s; q >= 0; q--) if (tak[q] !== PN) { b = q; break; } cdesc[s] = b >= 0 && tdesc[b]; }
  let takCents = null, dumCents = null, clpCents = null;
  if (bluesCh) {
    const ascC = SCI.ascC;
    const degCents = d => { const o = Math.floor(d / N); return ascC[((d % N) + N) % N] + 1200 * o; };
    const dom = [0, 400, 700, 1000];                      // dominant 7th: root, maj 3rd, 5th, b7
    const nearDom = (rootDeg, base) => { const rc = degCents(rootDeg); let best = base, bd = 1e9; for (let o = -4; o <= 4; o++) for (const off of dom) { const c = rc + off + 1200 * o; const dd = Math.abs(c - base); if (dd < bd) { bd = dd; best = c; } } return best; };
    takCents = new Array(len).fill(null); dumCents = new Array(len).fill(null); clpCents = new Array(len).fill(null);
    for (let s = 0; s < len; s++) {
      const seg = segOf(s);
      if (tak[s] !== PN) takCents[s] = takIsChord[s] ? nearDom(segRoot[seg], degCents(tak[s])) : degCents(tak[s]);
      if (dum[s] !== PN) dumCents[s] = degCents(segRoot[seg]);                 // bass on the chord root
      if (clp[s] !== PN) clpCents[s] = nearDom(segRoot[seg], degCents(clp[s])); // clap lands on a chord tone
    }
  }
  return { tak, dum, clap: clp, span, lo, hi, per, nPhr, ends: phrEnds, tmap, cmap, tdesc, cdesc, modInfo, takCents, dumCents, clpCents, prog: westCh ? segRoot.map((r, i) => (['I','II','III','IV','V','VI','VII'][r] || (r + 1)) + (segDim[i] ? '\u00b0' : '')) : null, chordN: westCh ? segSet[0].size : 0 };
}
function pitchFreq(P, deg, isDum, isClap, m, desc) {
  deg += (P.octave | 0) * SC(P.scale).n1;   // Octave offset: shift the whole GEN (e.g. -1 for a bassline)
  const home = homeTonic(P), absT = m ? home + m.T : home;
  const cents = pitchCentsAbs(m ? m.sc : P.scale, deg, desc, absT);
  return 261.6256 * Math.pow(2, cents / 1200) * (isClap && P.clapUp ? 2 : 1);
}

// ---- WIRE: pitch feeds back into the rhythm. wire 0 = independent (no change). Mutates hits/ratchet/pitch arrays in place. ----
function applyWire(P, dum, tak, clapHits, pit, heads, len, bar) {
  const w = P.wire;
  pit.dgate = new Array(len).fill(100); pit.tgate = new Array(len).fill(100); pit.cgate = new Array(len).fill(100);
  pit.wired = { dropped: 0, ratchets: 0, pulled: 0 };
  if (!w) return;
  const SCW = SC(P.scale), NN = SCW.n1, FIF = SCW.fi, THI = SCW.th;
  const role = d => { const m = ((d % NN) + NN) % NN; return (m === 0 || m === FIF) ? 0 : (m === THI ? 1 : 2); }; // 0 anchor, 1 chord, 2 tension
  const VB = [250, 50, -300], GB = [50, 0, -40];
  const shape = (hits, degs, gate) => {
    for (let s = 0; s < len; s++) if (hits[s] && degs[s] !== PN) {
      const r = role(degs[s]);
      hits[s] = Math.max(1, Math.min(127, (hits[s] * (1000 + (w * VB[r] / 1000 | 0)) / 1000) | 0));
      gate[s] = 100 + (w * GB[r] / 1000 | 0);
    }
  };
  const protect = new Set(pit.ends || []);
  const evoEp = pit.per ? (bar / pit.per | 0) : 0;
  // hit moving (Tak): leap -> rest after, stepwise pair -> ratchet
  let prev = PN, prev2 = PN, leapPending = false;
  for (let s = 0; s < len; s++) {
    if (!tak.hits[s] || pit.tak[s] === PN) continue;
    const h = stepHash(P.seed ^ 0x51DE, s + 64 * evoEp);
    const d = pit.tak[s];
    if (leapPending && !protect.has(s) && (h % 1000) < (w * 600 / 1000 | 0)) {
      tak.hits[s] = 0; pit.tak[s] = PN; pit.wired.dropped++; leapPending = false; prev2 = prev; continue;
    }
    leapPending = prev !== PN && Math.abs(d - prev) >= 3;
    if (prev !== PN && prev2 !== PN && Math.abs(d - prev) === 1 && Math.abs(prev - prev2) === 1 && ((h >>> 10) % 1000) < (w * 500 / 1000 | 0)) {
      if (!tak.ratchet[s]) { tak.ratchet[s] = 1; pit.wired.ratchets++; }
    }
    prev2 = prev; prev = d;
  }
  // resolution pull: a Tak root note shortly before a cell head pulls a Dum onto that head
  for (let s = 0; s < len; s++) {
    if (!tak.hits[s] || pit.tak[s] !== 0 || heads.has(s)) continue;
    let hd = -1; for (let k = 1; k <= 2; k++) if (heads.has((s + k) % len)) { hd = (s + k) % len; break; }
    if (hd < 0 || dum.hits[hd]) continue;
    const h = stepHash(P.seed ^ 0x9011, s + 64 * evoEp);
    if ((h % 1000) < (w * 700 / 1000 | 0)) { dum.hits[hd] = 90; dum.prob[hd] = 100; pit.dum[hd] = 0; pit.wired.pulled++; }
  }
  shape(dum.hits, pit.dum, pit.dgate);
  shape(tak.hits, pit.tak, pit.tgate);
  shape(clapHits, pit.clap, pit.cgate);
}

// ---- ORNAMENT: dynamics, register, slides, trills, graces. Hit properties (velocity, ratchet, ghost, unison with Dum) choose the move.
// orn 0 = plain (nothing changes). Deterministic per step; Evolve re-rolls it per period like the notes.
function applyOrnament(P, dum, tak, clapHits, pit, heads, len, bar) {
  const O = P.orn;
  pit.tslide = new Array(len).fill(0); pit.dslide = new Array(len).fill(0);
  pit.ttrill = new Array(len).fill(0); pit.toct = new Array(len).fill(0);
  pit.gdeg = new Array(len).fill(-99);
  pit.ornCount = { slides: 0, trills: 0, octaves: 0, graces: 0, unison: 0 };
  if (!O) return;
  const evoEp = pit.per ? (bar / pit.per | 0) : 0;
  const H = (s, salt) => stepHash(P.seed ^ salt, s + 64 * evoEp);
  const takSteps = []; for (let s = 0; s < len; s++) if (tak.hits[s] && pit.tak[s] !== PN) takSteps.push(s);
  const endSet = new Set(pit.ends || []);
  // phrase starts: first Tak note and the first one after each phrase end
  const starts = new Set(); let startNext = true;
  for (const s of takSteps) { if (startNext) { starts.add(s); startNext = false; } if (endSet.has(s)) startNext = true; }
  for (let k = 0; k < takSteps.length; k++) {
    const s = takSteps[k], h = H(s, 0x0E4A), h2 = H(s, 0x0E4B);
    const gap = k + 1 < takSteps.length ? takSteps[k + 1] - s : len - s;
    // hit property -> pitch: Tak on a Dum hit doubles the Dum degree an octave up
    if (dum.hits[s] && pit.dum[s] !== PN && (h % 1000) < (O * 400 / 1000 | 0)) { pit.tak[s] = pit.dum[s] + SC(P.scale).n1; pit.ornCount.unison++; }
    // register: phrase start jumps up; strong hit off the head jumps up
    if (starts.has(s) && ((h >>> 8) % 1000) < (O * 450 / 1000 | 0)) { pit.toct[s] = 1; pit.ornCount.octaves++; }
    else if (tak.hits[s] >= 105 && !heads.has(s) && ((h >>> 8) % 1000) < (O * 500 / 1000 | 0)) { pit.toct[s] = 1; pit.ornCount.octaves++; }
    // articulation by hit properties
    if (tak.ratchet[s] && ((h2 >>> 4) % 1000) < (O * 800 / 1000 | 0)) { pit.ttrill[s] = 1; pit.ornCount.trills++; }
    else if (gap >= 3 && ((h2 >>> 4) % 1000) < (O * 600 / 1000 | 0)) { pit.ttrill[s] = 1; pit.ornCount.trills++; }
    else if (((h2 >>> 14) % 1000) < (O * 450 / 1000 | 0)) { pit.tslide[s] = -150; pit.ornCount.slides++; }
    // dynamics: humanize +-20% at full, swell toward phrase end
    const d = (((h >>> 16) % 401) - 200) * O / 1000 | 0;
    tak.hits[s] = Math.max(1, Math.min(127, (tak.hits[s] * (1000 + d) / 1000) | 0));
    if (endSet.has(s)) tak.hits[s] = Math.min(127, (tak.hits[s] * (1000 + (O * 150 / 1000 | 0)) / 1000) | 0);
  }
  // Dum: slide up from a fifth below on strong hits, velocity humanize
  for (let s = 0; s < len; s++) if (dum.hits[s] && pit.dum[s] !== PN) {
    const h = H(s, 0xD0E4);
    if (dum.hits[s] >= 90 && (h % 1000) < (O * 400 / 1000 | 0)) { pit.dslide[s] = -700; pit.ornCount.slides++; }
    const d = (((h >>> 12) % 301) - 150) * O / 1000 | 0;
    dum.hits[s] = Math.max(1, Math.min(127, (dum.hits[s] * (1000 + d) / 1000) | 0));
  }
  // ghosts become pitched grace notes: one degree below the next Tak note
  for (let s = 0; s < len; s++) if (tak.orn[s]) {
    let nx = -1; for (let k = 0; k < takSteps.length; k++) if (takSteps[k] > s) { nx = takSteps[k]; break; }
    if (nx >= 0 && (H(s, 0x6AC3) % 1000) < (O * 900 / 1000 | 0)) { pit.gdeg[s] = pit.tak[nx] - 1; pit.ornCount.graces++; }
  }
}

// Call & Answer coupling: Dum calls, Tak answers in the gaps. Hit positions stay; only the play chance moves.
// Same step as a Dum hit: Tak chance x0.10 (min 5). Step after a Dum hit: x0.40. Gap (no Dum on step or step before): at least 90.
function callAnswerProb(dum, tak, len) {
  for (let s = 0; s < len; s++) {
    if (!tak.hits[s] && !tak.orn[s]) continue;
    const prev = dum.hits[(s + len - 1) % len];
    let p = tak.prob[s];
    if (dum.hits[s]) p = Math.max(5, (p * 10 / 100) | 0);
    else if (prev) p = (p * 40 / 100) | 0;
    else p = Math.max(p, 90);
    tak.prob[s] = p;
  }
}

// Call & Answer: clap yields to the call and the answer. The denser the clap, the more it yields on steps where Dum/Tak play.
// Occupied step chance = max(20, 80 - 2*load%) (Dum step x0.7); free steps and the final clap stay at 100.
function clapAnswerProb(dum, tak, clap, len) {
  let n = 0, last = -1; for (let s = 0; s < len; s++) if (clap[s]) { n++; last = s; }
  const load = n * 100 / len | 0, occ = Math.max(20, 80 - 2 * load);
  const pr = new Array(len).fill(100);
  for (let s = 0; s < len; s++) {
    if (!clap[s] || s === last) continue;
    const d = !!dum.hits[s], t = !!tak.hits[s];
    if (d && t) pr[s] = (occ * 70 / 100) | 0;
    else if (d) pr[s] = (occ * 70 / 100) | 0;
    else if (t) pr[s] = occ;
  }
  return pr;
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
  if (state.coupling === COUPLE_CALL_ANSWER) callAnswerProb(dum, tak, len);
  const clap = evalClap(len, state.clapMacro, cellsBlend, state.meter, state.grid, dum, tak, state.coupling, state.dum.seed ^ 0xC1A90000);
  computed.dum = dum; computed.tak = tak; computed.clap = clap;
  { const hs = new Set(); let pp = 0; for (const c of cellsBlend) { hs.add(pp); pp += c; }
    computed.pitch = evalPitch(state.pitch, state.dyn, dum.hits, tak.hits, clap, hs, len, barCount, dum.weight, tak.weight);
    applyWire(state.pitch, dum, tak, clap, computed.pitch, hs, len, barCount);
    applyOrnament(state.pitch, dum, tak, clap, computed.pitch, hs, len, barCount); }
  computed.clapProb = state.coupling === COUPLE_CALL_ANSWER ? clapAnswerProb(dum, tak, clap, len) : new Array(len).fill(100);
}


let barCount=0;
module.exports={state,computed,evaluate,setBar:(n)=>{barCount=n;state.barPhase=n&3;},xor32,intiqalTargets,...(typeof SC!=="undefined"?{SC,KEYS106,MAQAM_SLOTS,tuned,homeTonic,pitchCentsAbs,pitchFreq}:{})};
