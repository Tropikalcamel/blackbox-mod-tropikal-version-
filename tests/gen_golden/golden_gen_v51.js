// Golden vector generator from emulator v51 engine (rhythm + Call & Answer). Usage: node golden_gen.js out.json
const E=require('./gen_engine_v51.js');
let r=0xC0FFEE; const rnd=n=>{r=E.xor32(r);return r%n;};
const out=[];
const meters=[...Array(15).keys()].map(i=>i+2), lens=[8,12,16,24,32,48,64];
for(let k=0;k<400;k++){
  const st=E.state;
  st.meter=meters[k%15]; st.seqLength=lens[(k*7)%7===0?rnd(7):rnd(7)];
  st.grouping=rnd(3); st.coupling=k%7; st.dyn=[0,1,50,100,rnd(101)][k%5];
  st.grid=[0,500,1000,rnd(1001)][k%4]; st.clapMacro=[0,1,49,50,99,100,299,300,799,800,1000,rnd(1001)][k%12];
  st.dum={density:rnd(1001),spread:rnd(1001),rotation:rnd(33)-16,drive:[0,333,334,666,667,1000,rnd(1001)][k%7],seed:(0x44554D31^k*2654435761)>>>0};
  st.tak={density:rnd(1001),spread:rnd(1001),rotation:rnd(33)-16,life:[0,50,500,950,1000,rnd(1001)][k%6],seed:(0x54414B31^k*40503)>>>0};
  const opts=[1,1,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3]; if(st.grouping>=( {2:1,3:1}[st.meter]||(st.meter==4||st.meter==5?2:3))) st.grouping=0;
  const bar=rnd(40); E.setBar(bar);
  E.evaluate(); const c=E.computed;
  out.push({p:JSON.parse(JSON.stringify({...st,bar})),
    dum:{w:c.dum.weight,h:c.dum.hits,o:c.dum.orn,g:c.dum.gate,p:c.dum.prob,r:c.dum.ratchet},
    tak:{w:c.tak.weight,h:c.tak.hits,o:c.tak.orn,g:c.tak.gate,p:c.tak.prob,r:c.tak.ratchet},
    clap:c.clap,cp:c.clapProb,cells:c.cellsBlend});
}
require('fs').writeFileSync(process.argv[2],JSON.stringify(out));
console.log(out.length,'vectors');
