'use strict';

(() => {
  const { icon } = Ghost;
  const key = (text, symbol='', state='') => `<span class="example-key ${state}">${symbol?icon(symbol):''}${text}</span>`;
  const row = (items, compact=false) => `<div class="example-row${compact?' compact':''}">${items}</div>`;
  const value = (text, reading, symbol) => `<div class="example-value">${icon(symbol)}${text}<b>${reading}</b></div>`;
  const number = (text, reading) => `<div class="example-number">${text}<b>${reading}</b></div>`;
  const adjust = (label, n) => `<div class="example-row example-adjust">
    <span>${label}</span><i>${icon('less')}</i><b>${n}</b><i>${icon('more')}</i>
  </div>`;
  const example = (title, symbol, contents) => `<figure class="guide-example">
    <figcaption>${icon(symbol)}${title}<span>Example</span></figcaption>${contents}
  </figure>`;
  const chart = (label, body, height, plot=false) => `<svg class="example-art${plot?' example-plot':''}"
    role="img" aria-label="${label}" viewBox="0 0 480 ${height}" preserveAspectRatio="${plot?'none':'xMidYMid meet'}"
    fill="none" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`;

  // Fixed samples keep the example independent of live sensor data.
  function trace(color, samples, x=0, y=0, width=480, height=100) {
    const points=samples.map((level,i)=>`${x+i*width/(samples.length-1)},${y+height*(1-level/100)}`).join(' ');
    return `<path d="M${points} V${y+height} H${x} Z" fill="${color}" opacity=".14"/>
      <polyline points="${points}" stroke="${color}" stroke-width="4" vector-effect="non-scaling-stroke"/>`;
  }

  const sound = [19,23,15,25,18,23,30,15,79,38,17,33,24,13,23,15,17];
  const shake = [8,14,10,9,15,7,13,9,88,47,20,14,12,10,11,9,8];
  const motion = [5,4,8,4,6,9,21,54,61,51,19,7,5,9,7,5,4];
  const radio = [12,21,23,17,18,18,16,32,39,36,25,35,36,32,21,18,19];
  const pin = '<path d="M240 0V100" stroke="#ffcb70" stroke-width="3"/>';

  function home() {
    const tools=['home','pke','evp','music','camera','rf','port'];
    const names=['Home','PKE','EVP','Box','Cam','RF','Port A'];
    const strip=tools.map((tool,i)=>`<span>${icon(tool)}${names[i]}</span>`).join('');
    const lines=[sound,shake,motion,radio].map((data,i)=>trace(Ghost.channels[i].color,data,0,i*44,480,40)).join('');
    return row(key('How to use','','on')+key('Review','folder')+key('Help','help'),true)+
      `<div class="example-strip">${strip}</div>`+
      chart('Four sensor traces',lines,176,true)+row(icon('card')+'<b>Card ready</b>');
  }

  function room() {
    return chart('A tablet on a tripod faces a door with a lamp beside it.',`
      <path d="M185 83L321 14V228L185 138Z" fill="currentColor" opacity=".1"/>
      <g stroke="currentColor" stroke-width="5">
        <path d="M12 240H465M299 240V19H412V240M312 239V32H400V239"/>
        <circle cx="382" cy="136" r="6" fill="currentColor"/>
        <rect x="32" y="58" width="155" height="102" rx="11" fill="#0d2138"/>
        <rect x="44" y="69" width="121" height="80" rx="3"/>
        <path d="M85 149V78H127V149M118 112v4M106 160V181M47 239L106 181L163 239M106 181V239"/>
        <circle cx="106" cy="181" r="8" fill="#0d2138"/>
      </g>
      <circle cx="176" cy="110" r="6" fill="#ffcb70"/>
      <g stroke="#ffcb70" stroke-width="5"><path d="M245 127V239M225 239H265M215 127H275L262 80H228Z" fill="#ffcb70"/>
      <path d="M213 79L204 68M245 65V51M276 79L285 68"/></g>`,255);
  }

  function experiment() {
    return chart('Motion rises at 10 seconds. Vibration rises at 30 seconds.',`
      ${trace('#72beff',[5,4,7,6,80,25,8,9,6,4,7,5,4,7,4,6,4,6,5,4,6,3,7,4,6],0,0,480,80)}
      ${trace('#f9c15f',[4,6,3,7,6,5,5,7,4,6,8,4,88,31,5,7,4,6,4,6,3,6,3,6,4],0,90,480,80)}
      <path d="M80 0V180M240 0V180" stroke="white" stroke-width="2" stroke-dasharray="5 6"/>`,180,true)+
      row('<small>0 s</small><small>60 s</small>')+
      row(icon('motion')+'<b>Wave</b>10 s'+icon('vibration')+'<b>Tap</b>30 s');
  }

  function notes() {
    return chart('A low note leaves a bright mark near the bottom. A high note leaves a mark near the top.',`
      <path d="M45 135H204M263 45H433" stroke="currentColor" stroke-width="37" opacity=".18"/>
      <path d="M45 135H204M263 45H433" stroke="currentColor" stroke-width="20" opacity=".5"/>
      <path d="M45 135H204M263 45H433" stroke="#8effdc" stroke-width="8"/>`,180,true);
  }

  // Each square represents one part of the camera view.
  function hand(thermal=false, replay=false) {
    const cells=[
      '......22......','...22.22.22...','...22.22.22...','...22.22.22.22',
      '...22.22.22.22','...22222222222','11.22333333222','12223333333322',
      '.1223333333322','..122333333221','...1223333221.','....12222221..',
      '.....122221...','.....222222...',
    ];
    const colors=thermal ? ['#294baf','#a5419b','#ff893e','#ffea68'] : ['#14283a','#2367a2','#59c3f5','#b3f7ff'];
    let squares='';
    const size=replay?10:16, cols=480/size, rows=16;
    for (let r=0;r<rows;r++) for (let c=0;c<cols;c++) {
      const offset=replay?c%16-Math.floor(c/16):c-8;
      const color=Number(cells[r-1]?.[offset]) || 0;
      const alpha=replay && (c<16 || c>=32) ? .35 : 1;
      squares+=`<rect x="${c*size}" y="${r*size}" width="${size-1}" height="${size-1}" fill="${colors[color]}" opacity="${alpha}"/>`;
    }
    return chart(thermal?'A yellow hand on a cooler blue wall.':'Bright squares show where a hand moved.',squares,rows*size);
  }

  function port() {
    return chart('The white plug fits into the red Port A socket beside the round jack.',`
      <rect x="30" y="8" width="420" height="87" rx="18" stroke="#b4cbe1" stroke-width="5" fill="#21374e"/>
      <circle cx="113" cy="51" r="26" stroke="#a2b5c6" stroke-width="7" fill="#050a0e"/>
      <rect x="182" y="20" width="120" height="64" rx="6" fill="#ff625e"/>
      <rect x="193" y="31" width="98" height="41" rx="2" fill="#581e24"/>
      <path d="M210 46V59M231 46V59M252 46V59M273 46V59" stroke="#ffd786" stroke-width="7"/>
      <path d="M210 201V244M231 201V244M252 201V244M273 201V244" stroke="#809cb4" stroke-width="11"/>
      <rect x="192" y="138" width="100" height="73" rx="5" fill="#edeff5"/>
      <path d="M206 167H279M206 180H279M206 193H279" stroke="#9eb4c5" stroke-width="5"/>
      <path d="M242 122V99M229 112L242 99L255 112" stroke="currentColor" stroke-width="6"/>`,248);
  }

  function distance() {
    return chart('The book stops the beam before it reaches the wall.',`
      <rect x="20" y="18" width="47" height="114" rx="8" stroke="currentColor" stroke-width="6"/>
      <path d="M67 46H445M67 111H235" stroke="currentColor" stroke-width="6" stroke-dasharray="10 10"/>
      <path d="M446 21V142" stroke="#bacddf" stroke-width="15"/>
      <path d="M234 76L276 62V128L234 143Z" fill="#ffd884" stroke="#ffd884" stroke-width="6"/>
      <path d="M246 73V136" stroke="#855a14" stroke-width="3"/>`,162);
  }

  // These examples follow the lesson order in guide-pages.js.
  const examples = [
    () => example('Home','home',home()),
    () => example('Trap Cam','camera',
      row(key('Trap Cam','camera')+key('Live view','','on'))+room()),
    () => example('Capture','card',
      value('With a card','Card ready','card')+value('No card','Check card','card')+
      row(key('Review','folder')+key('Refresh','reset'))+row(key('1 min test','clock','on'))),
    () => example('Set timer','clock',
      row(key('Until I stop','right')+key('Set timer','clock','on'))+
      adjust('Hours','00')+adjust('Minutes','01')+row(key('Use timer','','filled'))),
    () => example('Capture options','grid',
      row(key('Options','grid','on'))+value('Save photos',key('OFF'),'camera')+
      value('Save sound clips',key('OFF'),'evp')+row(key('Apply','','filled'))),
    () => example('Capturing','rec',
      row(key('Arm all sensors','rec','filled'))+number('Time left','00:00:24')+
      value('Findings','2','folder')),
    () => example('One minute','clock',
      row(key('Arm all sensors','rec','filled'))+experiment()),
    () => example('Capture','rec',
      row(key('Until I stop','right','on')+key('Set timer','clock'))+
      row(key('Arm all sensors','rec','filled'))+number('Time running','01:08:16')+
      row(key('Stop and save','','stop'))),
    () => example('Review','folder',
      row(key('Last capture','folder')+key('Review','','on'))+number('Start time','19:31:00')+
      row(icon('clock')+'<b>1 min</b>'+icon('folder')+'2 findings')+row(key('Sessions','','filled'))),
    () => example('Review','folder',
      row(key('Timeline','trend')+key('Star','star'))+
      `<div class="example-findings">
        ${row(icon('motion')+'<b>19:31:10</b>Motion 24%')}
        ${row(icon('pke')+'<b>19:31:30</b>2 sensors')}
      </div>`+row(key('Play sound','play')+key('View photo','camera'))),
    () => example('Motion replay','motion',
      row(key('Motion replay','play','on'))+hand(false,true)+
      row(key('Before')+key('At trigger','','on')+key('After'),true)),
    () => example('19:31:30','clock',
      row(key('All')+key('2+ sensors','','on')+key('Play sound','play'),true)+
      row(icon('evp')+'<b>Sound</b>69 dB')+chart('Sound rises at the center mark.',trace('#61eac1',sound)+pin,100,true)+
      row(icon('vibration')+'<b>Vibration</b>99 mg')+chart('Vibration rises at the same time.',trace('#f9c15f',shake)+pin,100,true)),
    () => example('Review','folder',
      row(key('All readings','log','on')+key('Findings','left'))+value('Motion','0%','motion')+
      value('Brightness','55%','sun')+row(key('-1 s','left')+key('+1 s','right'))),
    () => example('Alert limits','pke',
      row(key('Alert limits','pke','on'))+adjust('Sound','15 dB')+adjust('Wait time','8 s')+row(key('Apply','','filled'))),
    () => example('PKE Meter','pke',
      number('Signal level','36 / 100')+chart('A previous peak is above the current level.',
        trace('currentColor',[18,29,16,26,31,17,22,73,44,21,32,26,36]),100,true)+
      row(icon('peak')+'<b>Peak</b>73')+row(key('Zero','zero')+key('Hold','pause'))),
    () => example('EVP Lab','evp',
      row(key('Record 5 s','rec','filled'))+notes()+row(key('Play 1x','play')+key('Play 0.5x','play'))),
    () => example('Trap Cam','camera',
      row(key('Motion glow','motion','on')+key('Arm trap','camera'))+hand()+row(icon('camera')+'<b>Photo at</b>20% motion')),
    () => example('Music Box','music',
      row(key('Light')+key('Medium','','on')+key('Heavy'))+row(icon('vibration')+'<b>Limit</b>45 mg')+
      chart('The tap rises above the dashed limit.',trace('#f9c15f',shake)+
        '<path d="M0 60H480" stroke="white" stroke-width="3" stroke-dasharray="9 8"/>',100,true)+
      row(icon('peak')+'<b>Peak</b>102 mg')+row(key('Arm music box','music','filled')+'<b>3 s</b>')),
    () => example('RF &amp; Drain','rf',
      row(key('Rescan 2.4 GHz')+key('Lock baseline','','on'))+
      value('Wi-Fi change','1 dB','rf')+value('Power drain','3137 mW','bolt')+value('Chip temperature','31.8 C','temp')),
    () => example('Port A','port',
      row(key('Port A','port','on')+key('Bench sim')+'<b>OFF</b>')+port()+row(icon('tick')+'<b>Sensor connected</b>')),
    () => example('U016','port',
      row(key('Thermal sensor','temp','on'))+hand(true)+row(icon('temp')+'<b>Lowest temperature</b>20.9 C')),
    () => example('U172','port',
      row(key('Tripwire','mark','on')+key('Arm tripwire'))+distance()+
      row(icon('mark')+'<b>Base</b>1250 mm')+row(icon('motion')+'<b>Crossing detected</b>550 mm')),
    () => example('U028 NCIR','port',
      row(key('Thermal sensor','temp','on'))+number('Object temperature','26.7 C')+value('Ambient','22.4 C','temp')),
    () => example('Review','folder',
      row(key('All')+key('Port A','port','on')+key('2+ sensors'),true)+
      value('ToF','550 mm','port')+value('Motion','24%','motion')+row(key('Arm all sensors','rec','filled'))),
  ];

  Ghost.guideExample = index => examples[index]();
})();
