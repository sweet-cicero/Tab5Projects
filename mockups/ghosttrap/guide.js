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
    const names=['Home','Score','Voice','Music','Camera','Radio','Port A'];
    const strip=tools.map((tool,i)=>`<span>${icon(tool)}${names[i]}</span>`).join('');
    const lines=[sound,shake,motion,radio].map((data,i)=>trace(Ghost.channels[i].color,data,0,i*44,480,40)).join('');
    return row(key('How to use','','on')+key('Review','folder')+key('Help','help'),true)+
      `<div class="example-strip">${strip}</div>`+
      chart('Four sensor traces',lines,176,true)+row(icon('card')+'<b>Card ready</b>');
  }

  function room() {
    const legs = [-1,1,0].map(side=>{
      const x=108+side*70, y=side?220:241;
      const joints=Array.from({length:8},(_,i)=>`
        <g transform="translate(${108+side*(11+7*i)} ${151+i*(side?8:11)})">
          <circle r="7" fill="#080b10" stroke="#758595" stroke-width="1.5"/>
          <path d="M-4 -2Q0 -4 4 -2" stroke="#758595" stroke-width="2"/>
        </g>`).join('');
      return `<path d="M108 143L${x} ${y}" stroke="#080b10" stroke-width="10"/>${joints}
        <circle cx="${x}" cy="${y}" r="8" fill="#57def3" stroke="#08131c" stroke-width="2"/>`;
    }).join('');
    const plots=[sound,shake,motion,radio].map((data,i)=>`
      <rect x="34" y="${34+i*17}" width="108" height="15" stroke="#214764"/>
      ${trace(Ghost.channels[i].color,data,36,34+i*17,104,14)}
      <rect x="148" y="${34+i*17}" width="31" height="15" fill="${i===3?'#57def3':'#15384d'}"/>
      <circle cx="163" cy="${41+i*17}" r="3.5" fill="${i===3?'#08131c':'#57def3'}"/>`).join('');
    return chart('The Tab5 sits on a black tripod with three blue feet. The camera faces a door beside a lamp.',`
      <path d="M187 62L321 14V228L187 71Z" fill="currentColor" opacity=".1"/>
      <g stroke="currentColor" stroke-width="5">
        <path d="M12 212H465M308 212V19H430V212M321 211V32H418V211"/>
        <circle cx="399" cy="126" r="6" fill="currentColor"/>
      </g>
      <g stroke="#ffcb70" stroke-width="5"><path d="M245 127V211M225 211H265M215 127H275L262 80H228Z" fill="#ffcb70"/>
      <path d="M213 79L204 68M245 65V51M276 79L285 68"/></g>
      ${legs}
      <rect x="94" y="115" width="28" height="8" fill="#758595"/>
      <circle cx="108" cy="133" r="12" fill="#15181d" stroke="#758595" stroke-width="2"/>
      <rect x="87" y="127" width="9" height="13" rx="3" fill="#758595"/>
      <path d="M94 144H122" stroke="#f2433f" stroke-width="3"/>
      <rect x="18" y="8" width="180" height="108" rx="5" fill="#080b10" stroke="white" stroke-width="4"/>
      <circle cx="188" cy="62" r="5" stroke="#a7b6c2" stroke-width="2"/>
      <circle cx="187" cy="61" r="1.5" fill="white"/>
      <rect x="32" y="20" width="148" height="84" fill="#041421"/>
      <path d="M37 26h6m10 0h6m10 0h6m10 0h6m10 0h6m10 0h6" stroke="#a7b6c2" stroke-width="4"/>
      <path d="M133 26h6" stroke="#f2433f" stroke-width="4"/>
      ${plots}`,255);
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

  function options(clips) {
    return example('Options','grid',
      value('Save motion frames',key('ON','','on'),'camera')+
      value('Save photos',key('OFF'),'camera')+
      value('Save sound clips',clips?key('ON','','on'):key('OFF'),'evp')+
      row(key('Cancel')+key('Apply','','filled')));
  }

  function motionReplay() {
    return chart('Bright cyan trails follow a hand in front of a door.',`
      <defs>
        <radialGradient id="guide-lamp"><stop stop-color="#ffd792"/><stop offset="1" stop-color="#635a54"/></radialGradient>
        <linearGradient id="guide-trail"><stop stop-color="#28e8ff" stop-opacity="0"/><stop offset="1" stop-color="#28e8ff"/></linearGradient>
        <path id="guide-wave" d="M110 82Q170 37 253 54M110 125Q170 80 253 97M110 168Q170 123 253 140"/>
      </defs>
      <rect width="480" height="220" fill="#635a54"/>
      <rect y="185" width="480" height="35" fill="#302523"/>
      <path d="M0 182H480" stroke="#b89c83" stroke-width="7"/>
      <path d="M55 186L7 220M124 186L95 220M183 186L170 220M297 186L310 220M356 186L385 220M425 186L473 220" stroke="#976547"/>
      <rect x="326" y="9" width="114" height="177" fill="#c9b49b"/>
      <rect x="334" y="18" width="98" height="167" fill="#976547" stroke="#302523" stroke-width="3"/>
      <path d="M344 30H378V90H344ZM388 30H422V90H388ZM344 109H378V173H344ZM388 109H422V173H388Z" stroke="#43281c" stroke-width="2"/>
      <circle cx="420" cy="99" r="6" fill="#ffcc82" stroke="#302523" stroke-width="2"/>
      <circle cx="72" cy="88" r="72" fill="url(#guide-lamp)"/>
      <path d="M72 90V191M46 191H98" stroke="#342826" stroke-width="6"/>
      <path d="M50 53H94L107 101H37Z" fill="#ffe5af"/>
      <g stroke="url(#guide-trail)">
        <use href="#guide-wave" stroke-width="20" opacity=".27"/>
        <use href="#guide-wave" stroke-width="11" opacity=".65"/>
        <use href="#guide-wave" stroke-width="5"/>
      </g>
      <path d="M227 224V170Q215 166 204 150L170 110C160 96 177 84 188 95L210 116L201 47
        C199 32 217 30 220 45L228 91L229 30C229 15 248 15 248 30L249 91L257 38
        C259 24 278 27 276 42L270 95L285 58C290 46 306 52 302 65L291 114
        Q295 160 273 173L275 224" fill="#da9a74" stroke="#33edff" stroke-width="6"/>
      <path d="M222 114Q242 117 261 118M230 138L277 128M218 127Q233 139 237 154" stroke="#bd7a58" stroke-width="2"/>`,220);
  }

  function hand(thermal=false) {
    const cells=[
      '......22......','...22.22.22...','...22.22.22...','...22.22.22.22',
      '...22.22.22.22','...22222222222','11.22333333222','12223333333322',
      '.1223333333322','..122333333221','...1223333221.','....12222221..',
      '.....122221...','.....222222...',
    ];
    const colors=thermal ? ['#294baf','#a5419b','#ff893e','#ffea68'] : ['#14283a','#2367a2','#59c3f5','#b3f7ff'];
    let squares='';
    const size=16, cols=480/size, rows=16;
    for (let r=0;r<rows;r++) for (let c=0;c<cols;c++) {
      const color=Number(cells[r-1]?.[c-8]) || 0;
      squares+=`<rect x="${c*size}" y="${r*size}" width="${size-1}" height="${size-1}" fill="${colors[color]}"/>`;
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
    () => options(false),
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
      row(key('Trails','','on')+key('Camera')+key('Grid'),true)+motionReplay()+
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
      value('Wi-Fi change','1 dB','rf')+value('Power drain','3137 mW','bolt')+value('Chip in Celsius','31.8 C','temp')),
    () => example('Optional sensor','port',
      row(key('Port A','port','on')+key('Bench sim')+'<b>OFF</b>')+port()+row(icon('tick')+'<b>Sensor connected</b>')),
    () => example('Optional U016 camera','port',
      row(key('Thermal sensor','temp','on'))+hand(true)+row(icon('temp')+'<b>Lowest temperature</b>20.9 C')),
    () => example('U172 doorway sensor','port',
      row(key('Tripwire','mark','on')+key('Arm tripwire'))+distance()+
      row(icon('mark')+'<b>Base</b>1250 mm')+row(icon('motion')+'<b>Crossing detected</b>550 mm')),
    () => example('Optional thermometer','port',
      row(key('Thermal sensor','temp','on')+'<b>U028 NCIR</b>')+number('Object temperature','26.7 C')+value('Ambient','22.4 C','temp')),
    () => example('Review','folder',
      row(key('All')+key('Port A','port','on')+key('2+ sensors'),true)+
      value('ToF','550 mm','port')+value('Motion','24%','motion')+row(key('Arm all sensors','rec','filled'))),
  ];

  function sensorLines() {
    const names=['Noise','Shakes','Picture changes','Wireless signals'];
    const samples=[sound,shake,motion,radio];
    return Ghost.channels.map(({name,icon:symbol,color},i)=>`
      <div class="example-sensor">
        <div>${icon(symbol)}${name}<small>${names[i]}</small></div>
        ${chart(name,trace(color,samples[i]),100,true)}
      </div>`).join('');
  }

  function flow(...steps) {
    return `<div class="example-flow">${steps.join(icon('right'))}</div>`;
  }

  function knock() {
    const samples=[1,2,3,2,1,2,3,2,1,2,3,1,6,26,42,19,33,19,22,17,7,12,5,3,6,4,2,3,2,1,3,1,2,3,1,2,1,2,1,3,2,1,2,1,2,3,1,2];
    return chart('One short knock in a five-second clip.',samples.map((a,i)=>
      `<path d="M${5+i*10} ${50-a}v${a*2}" stroke="currentColor" stroke-width="6"/>`).join(''),100,true);
  }

  function compareSounds() {
    const quiet=[8,10,7,9,11,8,9,8,10,7,9,8,11,10,7,9,8];
    const graph=levels=>chart('Sound and vibration',trace('#61eac1',sound,0,0,480,48)+
      trace('#f9c15f',levels,0,52,480,48),100,true);
    return row(icon('evp')+'<b>Tap</b>Sound and vibration')+graph(shake)+
      row(icon('evp')+'<b>Clap</b>Sound only')+graph(quiet);
  }

  const huntExamples = [
    () => example('First hunt','home',flow(
      key('Watch the room','camera'),key('Mark a time','clock'),key('Review the clues','folder','on'))),
    () => example('Home','home',sensorLines()),
    () => example('Sound','evp',
      value('Quiet room','36 dB','evp')+chart('The sound rises from 36 dB to 69 dB.',trace('#61eac1',sound)+pin,100,true)+
      value('19:31:30','69 dB','clock')),
    examples[1],
    examples[3],
    () => options(true),
    () => example('Capture','rec',
      value('Card','Card ready','card')+row(key('Arm all sensors','rec','filled'))+number('Time left','00:01:00')),
    examples[6],
    examples[9],
    examples[10],
    examples[11],
    () => example('19:31:30','clock',
      value('Sound level','69 dB','evp')+row(key('Play sound','play','on')+key('View photo','camera'))+
      knock()+row(icon('radioWaves')+'<b>Sound clip</b>5 s')),
    () => example('Two tests','vibration',compareSounds()),
    () => example('Review','folder',
      number('Quiet room','No findings')+row(key('All readings','log','on'))),
    examples[7],
    () => example('Home','home',flow(
      row(key('Set timer','clock')+key('Options','grid')),key('Arm all sensors','rec','filled'),key('Review','folder'))),
  ];

  const loreExamples = [
    examples[15], examples[17], examples[10], examples[12],
    () => example('Radio signals','rf',
      number('Wi-Fi signal change','1 dB')+chart('A brief signal change.',trace('#72beff',radio),100,true)+
      row('<b>Wi-Fi networks</b>5<b>BLE devices</b>3')),
    () => example('Power drain','bolt',
      number('Power use','3137 mW')+chart('Power use rises during the scan.',
        trace('#f9c15f',[10,13,10,14,9,28,65,72,67,73,59,20,11,9,12]),100,true)+
      row('<small>Before a scan</small><small>After the scan</small>')),
    () => example('Chip temperature','temp',
      number('Inside the tablet','31.8 C')+chart('The chip warms up.',
        trace('#61eac1',[14,19,21,28,35,41,45,49,52,54,60,62,66,70]),100,true)+
      row('<small>At startup</small><small>Later</small>')),
    examples[14],
    () => example('Magnetic sensor','port',
      row(key('Port A','port')+key('EMF meter','','on'))+number('Magnetic field change','10.4 mG')+
      row(key('Zero magnetic field','zero','filled'))),
    examples[20], examples[22], examples[21],
  ];

  function section(name, pages, visuals) {
    return { name, pages: pages.map(page=>page.split('\n')), visuals, index: 0 };
  }

  function createGuide() {
    const sections = {
      hunt: section('First hunt', Ghost.firstHunt, huntExamples),
      topic: section('Topic', Ghost.guidePages, examples),
      lore: section('Ghost lore', Ghost.ghostLore, loreExamples),
    };
    let mode='hunt';

    function reset() {
      mode='hunt';
      for (const group of Object.values(sections)) group.index=0;
    }

    // Return false to close the guide. Close keeps the position until the next boot.
    function move(action, selection) {
      const group=sections[mode];
      if (action==='restart') reset();
      else if (action==='topic') {
        mode='topic';
        sections.topic.index=Number(selection);
      } else if (action==='lore') {
        mode='lore';
        sections.lore.index=0;
      } else if (action==='hunt' || action==='topics') mode=action;
      else if (group && action==='back') group.index=Math.max(0,group.index-1);
      else if (group && action==='next') {
        if (group.index+1<group.pages.length) group.index++;
        else if (mode==='lore') mode='hunt';
        else {
          if (mode==='hunt') reset();
          return false;
        }
      }
      return true;
    }

    const button = (action, label, symbol) =>
      `<button data-tip="${action}" class="pad">${icon(symbol)}${label}</button>`;
    const huntButton = button('hunt','First hunt','left');
    const topicsButton = button('topics','Topics','log');

    function topicList() {
      return `<p>Pick a topic. For the browser controls, tap Help.</p>
        <div class="guide-topics">${sections.topic.pages.map(([name],i)=>`
          <button class="pad" data-tip="topic" data-page="${i}">
            <span>${Ghost.two(i+1)}</span>${name}${icon('right')}
          </button>`).join('')}
        </div>`;
    }

    function lesson({pages, visuals, index}) {
      const [title,...lines]=pages[index];
      const last=index===pages.length-1;
      const done=mode==='hunt'?'Go to Home':'Done';
      const symbol=mode==='hunt'?'home':'tick';
      return `<div id="guide-page">
          <div class="guide-steps">
            <h3>${title}</h3>
            ${lines.map(line=>`<p>${line}</p>`).join('')}
          </div>
          ${visuals[index]()}
        </div>
        <footer>
          <button data-tip="back" class="pad" ${index===0?'disabled':''}>${icon('left')}Back</button>
          ${mode==='lore'?huntButton:topicsButton}
          <button data-tip="next" class="pad primary" aria-describedby="guide-page">
            ${last?done:'Next'}${icon(last?symbol:'right')}
          </button>
        </footer>`;
    }

    function render() {
      const group=sections[mode];
      const links=mode==='lore' ? topicsButton :
        button('lore','Ghost lore','star')+(mode==='hunt'?button('restart','Restart','reset'):huntButton);
      return `<div class="tab5-guide">
        <header>${icon(mode==='hunt'?'pke':'grid')}<h2>${group?group.name:'Topics'}</h2>
          ${group?`<span>${group.index+1} / ${group.pages.length}</span>`:''}
          ${links}${button('exit','Close','close')}
        </header>
        ${group?lesson(group):topicList()}
      </div>`;
    }

    return {move, render, reset,
      get topicsOpen() { return mode==='topics'; },
      get topic() { return sections.topic.index; },
      set topic(i) { sections.topic.index=i; },
    };
  }

  Ghost.guideExample = index => examples[index]();
  Ghost.createGuide = createGuide;
})();
