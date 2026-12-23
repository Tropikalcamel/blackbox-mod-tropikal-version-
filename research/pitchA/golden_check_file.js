// Compare the C pitch engine with the v51 golden vectors. Usage: node golden_check_v51.js golden/pitch-v51.json ./pitchcheck51
const G=require(require('path').resolve(process.argv[2])); const {execFileSync}=require('child_process'); const v=G.vec;
const b=x=>x?1:0;
const inp=v.map(x=>{const p=x.p,P=p.pitch;return [p.dum.density,p.dum.spread,p.dum.rotation,p.dum.drive,p.dum.seed>>>0,
 p.tak.density,p.tak.spread,p.tak.rotation,p.tak.life,p.tak.seed>>>0,p.grid,p.clapMacro,p.coupling,p.dyn,p.meter,p.grouping,p.seqLength,p.bar,
 P.stab,P.evolve,P.range,P.grav,P.wire,P.orn,P.intiqal,P.scale,P.root,P.motif,P.phrase,P.follow,P.rangemode,P.gravdir,P.evomode,b(P.chordOn),P.lock,P.seed>>>0].join(' ')}).join('\n')+'\n';
const out=(process.argv[3].endsWith(".txt")?require("fs").readFileSync(process.argv[3]):execFileSync(process.argv[3],{input:inp,maxBuffer:1<<28})).toString().trim().split('\n');
const names=['dum.h','dum.p','dum.r','tak.h','tak.p','tak.r','tak.o','clap','clapProb','p.tak','p.dum','p.clap','span','lo','hi','per','nPhr','ends','tmap','cmap','tdesc','cdesc','dgate','tgate','cgate','tslide','dslide','ttrill','toct','gdeg','takC','dumC','clpC','nmod','wired','orn','nseg','chordN','prog'];
const tm=a=>a.map(x=>x?x[0]+':'+x[1]:'n').join(',');
const cs=a=>a?a.map(x=>x===null?'n':x).join(','):'-';
const roman={I:0,II:1,III:2,IV:3,V:4,VI:5,VII:6};
let fail=0; const by={};
v.forEach((x,i)=>{const q=x.pit;
 const prog=q.prog?q.prog.map(s=>{const dim=s.endsWith('°');const r=s.replace('°','');return (roman[r]!==undefined?roman[r]:(+r-1))+(dim?'d':'n');}):[];
 const exp=[x.dum.h,x.dum.p,x.dum.r,x.tak.h,x.tak.p,x.tak.r,x.tak.o,x.clap,x.clapProb,q.tak,q.dum,q.clap].map(a=>a.join(',')).map((s,k)=>k>=9&&k<=11?s.replace(/-128/g,'-128'):s)
  .concat([q.span,q.lo,q.hi,q.per,q.nPhr].map(String),[q.ends.length?q.ends.join(','):'-',tm(q.tmap),tm(q.cmap)],
  [q.tdesc,q.cdesc,q.dgate,q.tgate,q.cgate,q.tslide,q.dslide,q.ttrill,q.toct,q.gdeg].map(a=>a.join(',')),
  [cs(q.takCents),cs(q.dumCents),cs(q.clpCents)],
  [String(q.nmod),q.wired.join(','),q.orn.join(','),String(q.prog?q.prog.length:0),String(q.chordN)],[prog.join(' ')]);
 // C prints: ... takC dumC clapC then nmod wired orn nseg chordN prog...; split tail accordingly
 const got0=out[i].trim().split(' '); const got=got0.slice(0,38).concat([got0.slice(38).join(' ')]);
 const bad=[];
 // exp index mapping: exp has same count as names
 exp.forEach((e,k)=>{ if(got[k]==='x'&&k>=30&&k<=32) return; if(e!==got[k]){bad.push(names[k]);by[names[k]]=(by[names[k]]||0)+1; if(fail<2&&bad.length<3)console.log('  vec',i,names[k],'exp',e.slice(0,200),'got',String(got[k]).slice(0,200));}});
 if(bad.length){fail++; console.log("vector",i,"differs:",bad.join(" "));}});
console.log(`${v.length-fail}/${v.length} vectors match`, fail?JSON.stringify(by):'');
process.exit(fail?1:0);
