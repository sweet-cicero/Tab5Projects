'use strict';

(() => {
  const { icon, two } = Ghost;
  const recording = [
    ['.playback','Play & reverse','Tap Play 1× for normal speed, Play 0.5× to slow whispers down, or Reverse to listen backward! Tap the same button to stop.'],
  ];
  const timer = [
    ['@unlimited','Until I stop','Tap Until I stop for an open-ended stakeout! Capture starts a fresh log folder automatically every 8 hours.'],
    ['@timer','Set timer','Tap Set timer to pick Hours and Minutes (from 1 minute up to 24 hours), then tap Use timer!'],
  ];
  const meters = [
    ['.scope-trace,.home-plot','8-second wave graph','Watch the last 8 seconds scroll in from left to right! The glowing dot marks right now, and amber marks a big spike.'],
    ['.arc','Peak dial','The glowing ring shows live sensor activity, and the bright marker holds your highest Peak!'],
    ['.meter-display','Field meter','Big digits show your live 0 to 100 activity score, with an orange bar holding your highest Peak!'],
    ['.readout','PKE signal level','Psychokinetic energy (PKE) comes from ghost-hunting stories! PKE Meter blends your 4 built-in sensors into one 0–100 score and 5 K-II light bars.'],
    ['.sensor-row:nth-child(1)','Built-in Sound (dB)','Two microphones listen for knocks and whispers! Tap this row to open EVP Lab and record a 5-second clip.'],
    ['.sensor-row:nth-child(2)','Built-in Vibration (mg)','Measures tiny floor and table shakes in milli-g (mg)! Tap this row to open Haunted Music Box.'],
    ['.sensor-row:nth-child(3)','Built-in Motion (%)','Shows what percent of the camera view just changed! Tap this row to open Trap Cam.'],
    ['.sensor-row:nth-child(4)','Built-in Radio (dB)','Tracks wireless signal shifts as people or objects bounce 2.4 GHz waves! Tap to open RF & Drain.'],
  ];
  const topics = {
    home: [
      ['@start','Arm all sensors','All 4 main sensors are built right in! Rest your Tab5 steady in a lit room, ask everyone first, and tap Arm all sensors to start watching.'],
      ...timer,
      ['@setup','Options','Always ask everyone before recording! All three media switches start ON. Tap Apply to save your choices, or Cancel to go back.'],
      ['@limits','Alert limits','Getting too many fan alerts? Tap +! Want to catch softer tiptoes? Tap −! Wait time spaces out clues in seconds.'],
      ['@testSensors','1 min test','Practice a 1-minute wave-and-knock hunt right in memory without saving any files!'],
      ['@demo','Night demo','Explore an 8-hour overnight sample hunt from 10 p.m. to 6 a.m. to practice solving clues!'],
      ['.last-run','Last capture','Jump straight into your newest hunt! If you have no hunts yet, try 1 min test or Night demo.'],
      ...meters,
      ['.home-stat','Built-in status bar','Check tablet battery power (mW), chip warmth (°C), Wi-Fi & Bluetooth Low Energy (BLE) counts, and microSD card status.'],
    ],
    pke: [
      ...meters,
      ['@hold','Hold and resume','Tap Hold to freeze a mystery spike on screen so you can inspect it! Tap Resume for live readings.'],
      ['@zero','Zero baseline','Hold steady and tap Zero to lock a calm room starting level and clear Peak back to 0.'],
      ['@clicks','Geiger clicks','Turn Sound on at the top, then tap Geiger! The clicks speed up faster and faster as the 5 light bars climb.'],
      ['@tuner','Spirit box (browser toy)','Open a playful radio word toy in the browser simulator. Real Capture hunts never log random words!'],
    ],
    evp: [
      ['.waterfall','Color sound waterfall','An electronic voice phenomenon (EVP) is a mystery whisper on tape! Top shows the Left mic and bottom shows Right; high whistles glow higher up.'],
      ['.balance','Left & Right compass','The dot slides toward whichever microphone heard a knock or whisper louder!'],
      ['.mic-status','Sound level (dB)','Shows room loudness in decibels (dB) and how high a sudden sound jumped above calm!'],
      ['@headphones','Speaker / Headphones','On your real Tab5, plugging in 3.5 mm headphones auto-mutes the speaker! Toggle it here to test.'],
      ['@record','Record 5 seconds','Always ask everyone first! Tap Record 5 s to capture a test clip, or Stop recording to finish early.'],
      ['.clip-status','Clip timer','Shows how long your clip is and counts seconds as you listen back.'],
      ...recording,
      ['@boost','Headphone boost','With Headphones active, tap Headphone boost to hear quiet whispers extra clearly!'],
    ],
    music: [
      ['.vibration-plot','Footstep seismograph','Watch floor and table shakes ripple across the chart! Crossing the dashed line sets off the spooky chime.'],
      ['.metric-row','Shake numbers (mg)','Now shows live shakes in milli-g (mg), Peak holds your biggest shake, and Triggers counts chime alerts!'],
      ['.thresholds','Light, Medium, or Heavy','Tap Light (18 mg) for soft tiptoes, Medium (45 mg) for knocks, or Heavy (110 mg) for big bumps.'],
      ['@arm','Arm Music Box','Tap Arm music box and wait 3 seconds! Any shake past your line plays the haunted melody and snaps a photo.'],
      ['@step','Test step','Once armed, tap Test step to simulate a spooky floorboard footstep!'],
      ['@chime','Test chime','Turn Sound on at the top, then tap Test chime to hear the haunted music box tune anytime.'],
      ['@peak','Reset peak','Clears Peak and Triggers back to zero so you can run your next experiment!'],
    ],
    camera: [
      ['.viewfinder','Motion meter (%)','Shows how much of the room picture changed! Watch out for ordinary suspects like lamps or car headlights.'],
      ['@webcam','Use camera','Ask everyone first! Tap Use camera to test with your computer webcam, or Stop camera when done.'],
      ['@setup','Camera capture','With your webcam on, tap Capture to test 2-second time-machine color motion replays!'],
      ['@filter:0','Motion trail','Paints glowing trails right over moving shapes while older trails slowly fade away!'],
      ['@filter:1','Motion only','Hides the still room dark so ONLY moving shapes light up on screen!'],
      ['@filter:2','Red night','Uses dim red colors to protect your night vision! Remember: cameras still need a room lamp on.'],
      ['@filter:3','Thermal preview','Previews a 32×24 heat map using Bench sim (or an optional Port A U016 thermal add-on on Tab5 — not needed to hunt!).'],
      ['@filter:4','Live view','Tap Use camera first to see a clean, unfiltered picture — great for aiming your tripod!'],
      ['@snap','Save a snapshot','Snaps a quick clue frame into the 4 bottom photo slots!'],
      ['@motion','Arm trap (20%)','Tap Arm trap while Trap Cam is open to auto-snap whenever movement hits 20%!'],
      ['@move','Test motion','Sends a practice ghost-wave across the grid when the webcam is off!'],
      ['.filmstrip','4 photo slots','Tap any of the 4 bottom thumbnails to zoom in big and check the frame edges!'],
      ['@evidence','Tool files','Peek at temporary photos and EVP clips from this browser session. For real hunts, tap Review!'],
    ],
    rf: [
      ['.rf-tabs','Traces · Wi-Fi · BLE','Switch between live dual Wi-Fi + BLE graphs, the ranked Wi-Fi router table, and the ranked Bluetooth Low Energy (BLE) device list!'],
      ['.radar-plot','Wi-Fi & BLE traces','Radio frequency (RF) tracks invisible wireless waves! Watch Wi-Fi and BLE decibel (dB) shifts and +new counts side by side — all built right in.'],
      ['@baseline','Lock baseline','Tap Lock baseline in a calm room to lock BOTH Wi-Fi and BLE! Then walk past your Tab5 to see signed dB shifts and NEW devices appear.'],
      ['@antenna','Antenna switch','Keep Internal 3D selected unless a grown-up snaps on an optional external MMCX antenna. Re-lock baseline after switching!'],
      ['@rescan','Rescan 2.4 GHz','Sweeps nearby Wi-Fi networks and BLE beacons right away.'],
      ['.instrument-panel canvas:first-of-type','Power drain (mW)','Ghost tales say spirits drain batteries — watch how a busy radio scan uses extra milliwatts (mW) all on its own!'],
      ['.instrument-panel canvas:last-of-type','Chip temperature (°C)','Measures the warm computer brain inside your Tab5 — not the air out in the room!'],
    ],
    port: [
      ['@sim','Bench sim (built-in!)','Port A add-ons are 100% optional! Tap Bench sim to try out all 3 optional tools right away with no extra hardware.'],
      ['@connect','Simulate add-on','Pretends an optional Port A add-on is plugged into your Tab5 so you can practice before ever buying one!'],
      ['@module:0','Optional EMF meter','Try in Bench sim! If you have an optional Port A magnetic sensor, read changes in milligauss (mG) near speakers or fans.'],
      ['@tare','Zero magnetic field','Hold steady and tap Zero magnetic field so you measure new magnetic jumps cleanly!'],
      ['@module:1','Optional Thermal sensor','Try in Bench sim! Supports an optional U016 32×24 thermal camera or an optional U028 spot infrared thermometer on Port A.'],
      ['@overlay','Trap Cam overlay','Sends your Bench sim or optional U016 heat map right onto Trap Cam!'],
      ['@thermalCam','Jump to Trap Cam','Opens Trap Cam with the Thermal heat-map filter turned on!'],
      ['@module:2','Optional Tripwire','Try in Bench sim! If you have an optional U172 doorway sensor on Port A, it watches a doorway up to 4 meters wide.'],
      ['@wire','Arm tripwire','Tap Arm tripwire to lock the wall distance, then tap Test spike to simulate someone crossing the doorway!'],
    ],
    setup: [
      ['@start','Start Capture','All 4 built-in sensors watch quietly together! Tap Start to begin, and tap Stop and review anytime.'],
      ...timer,
      ['.inputs','Active sensors','Your 4 built-in sensors are always ready! Optional Port A add-ons join automatically only if turned on.'],
      ['.sensitivity','Motion trigger','Pick how much of the view must move: 5% catches tiny waves, while 20% waits for bigger shapes.'],
      ['@motionFrames','Save motion frames','Works like a 2-second time machine: keeps color video from 2 s before motion until 2 quiet seconds after!'],
      ['@frames','Save photos','Saves a 24-bit BMP snapshot with each clue so you can tap View photo in Review!'],
      ['@audio','Save sound clips','Saves a WAV sound recording with each clue (matching the full motion clip!) so you can tap Play sound in Review!'],
      ['@applyOptions','Apply choices','Saves your switches and returns to Home. Your Tab5 remembers them even after turning off!'],
      ['@cancelOptions','Cancel','Goes back without changing your previous Option switches.'],
      ['@dim','Auto dim (30 s)','Dims the screen dark after 30 quiet seconds to save battery while every sensor keeps watching!'],
      ['.setup-status','Detective pre-flight','Check battery, clock, and card space before a long stakeout. Optional Port A stays Empty when unplugged!'],
      ['@demo','Night demo','Loads a fun 8-hour overnight sample hunt from 10 p.m. to 6 a.m. so you can practice solving clues!'],
    ],
    limits: [
      ['.limits-list','Tune alert limits','Getting too many fan alerts? Tap +! Want to catch softer tiptoes? Tap −! Wait time spaces out findings in seconds.'],
      ['@defaultLimits','Defaults','Resets back to Ghost Detective starting limits (15 dB Sound, 45 mg Vibration, 10% Motion, 6 dB Radio, 8 s Wait time).'],
      ['@applyLimits','Apply limits','Saves your alert limits and returns to Home!'],
      ['@cancelLimits','Cancel','Returns to Home without changing your alert limits.'],
    ],
    timer: [
      ['.timer-unit:first-child','Hours','Tap + or − to set Hours (up to 24 hours for a full day-and-night watch!).'],
      ['.timer-unit:last-child','Minutes','Tap + or − to set Minutes (1 minute is awesome for a quick wave-and-knock test!).'],
      ['.durations','Quick preset buttons','Tap 15 min, 1 h, 4 h, or 8 h to set a stakeout time in one click!'],
      ['@setTime','Use timer','Locks in your countdown time and goes back so you can tap Arm all sensors!'],
      ['@cancelTime','Cancel','Goes back and keeps your old timer setting.'],
    ],
    live: [
      ['.dim-screen span:last-child','Tap to wake','Shh — sensors are still watching in the dark! Tap once anywhere to peek at the timer and clue count.'],
      ['.elapsed,.camera-active .live-summary','Stakeout clock','Watch Time left count down (or Time running count up on Until I stop).'],
      ['.live-summary','Clues caught so far','Counts your findings! Fast double-knocks within 8 seconds group neatly into one multi-sensor clue.'],
      ['.live-readings,.camera-active .frame-grid','Live sensor watch','Every second is logged to your hunt file — even calm seconds that stay below the alert limit!'],
      ['@sleep','Dim screen now','Tap Dim screen to test night stealth mode right away, then tap the dark screen once to wake it.'],
      ['@spike','Test spike','Fires a practice multi-sensor burst so you can see how Capture marks a clue!'],
      ['@markMoment','Mark time','Drops a manual detective bookmark with the current motion grid (wait 8 s between marks).'],
      ['@forward','Fast-forward demo','Fills the rest of the practice hunt with sample clues and jumps straight to Review!'],
      ['@finish','Stop and save','Finishes your stakeout and opens Review so you can inspect every clue!'],
    ],
    list: [
      ['.session-item,.session-items h3','Saved hunts list','Tap any hunt by date and time to open its clues! Each row shows hunt length and total findings.'],
      ['@importFolder','Open Tab5 SD folder','1-click computer review! Pick your copied microSD card folder (or GT/00000007) to load LOG.CSV, BMP photos, WAV clips, GRD grids, and GTC2 color video!'],
      ['@import','Open log','Open a single Tab5 LOG.CSV file, an exported GhostTrap ZIP, or session.json.'],
      ['@evidence','Tool files','Check temporary snapshots and EVP test clips from this browser tab.'],
      ['@demo','Night demo','Open an 8-hour sample stakeout packed with multi-sensor clues, clips, and motion trails!'],
      ['@setup','Capture options','Check your switches and start a fresh practice hunt.'],
    ],
    results: [
      ['.filter-bar','2+ sensors & filters','Tap 2+ sensors to spot your strongest clues where two or more sensors jumped at once! Tap Starred for your favorites, or All to see everything.'],
      ['.timeline','Diamond timeline','Every diamond is a clue! Tap any diamond to jump right to that moment. Orange bars mark any pause in the log.'],
      ['.findings-list','Clue list by time','Tap any timestamped clue row! Look for multi-sensor hits like Sound + Vibration from a knock.'],
      ['.event-lines','8-second clue graphs','The center line marks the exact clue second, with 8 seconds before and after! Compare lines to test ordinary suspects.'],
      ['@frame','Motion replay','Open your 2-second time-machine replay to watch what moved before, during, and after the trigger!'],
      ['@image','View photo','Zoom in on the 640×360 camera picture from this clue — check the edges for pets, shadows, or hands!'],
      ['@detail','All readings','Check every single sensor number second by second (even quiet seconds with zero findings!).'],
      ['[data-act="listen"], .sound-modes','Play sound (1x / 0.5x / Reverse)','Tap Play sound to pick 1x, 0.5x slow-motion, or Reverse for the saved WAV clue! Close your eyes and guess before sharing hints.'],
      ['@bookmark','Star favorite clue','Tap Star to bookmark your coolest mystery clues! On Tab5, stars save right to STARS.TXT on your microSD card.'],
      ['.event-actions','Prev & Next clue','Step backward or forward through your filtered clue list!'],
      ['@download','Export ZIP','Save a neat ZIP bundle of this hunt so you can share it or open it again later with Open log!'],
      ['@remove','Delete','Clean up a single practice finding (keeping the rest of your hunt!) or delete the whole session.'],
      ['@sessions','Sessions','Go back to your full list of hunts and root microSD files.'],
    ],
    detail: [
      ['.reading-date','Exact second','Shows the exact date and clock second you are inspecting.'],
      ['.reading-grid > div:first-child','Every sensor number','0 means calm, and a dash (–) means no data that second. Remember: Chip temp measures the tablet brain, not room air!'],
      ['.capture-buttons','Step through time','Tap −1 s or +1 s to step one second at a time, or −60 s / +60 s to jump a whole minute!'],
    ],
    frame: [
      ['.frame-grid','Time-machine video','Clips start up to 2 seconds BEFORE motion! Orange highlights brand-new movement while blue traces the earlier path.'],
      ['.replay-seek','Time scrub bar','Drag the slider back and forth to freeze any frame! During any card pause, the last good camera frame holds steady.'],
      ['.replay-modes','Trails / Camera / Grid','Peel back Trails to inspect the clean Camera picture, or tap Grid to see the 24×14 motion zones!'],
      ['.frame-info','Seconds from trigger','0.00 s is the exact trigger moment! Minus (−) is before the trigger; plus (+) is after.'],
      ['.frame-controls','Before / At trigger / After','Jump straight around the 0.00 s peak, or tap Pause / Replay to study the path!'],
    ],
    image: [
      ['.frame-grid','Clue photo','Inspect the 640×360 snapshot saved at the exact moment of this finding!'],
      ['.frame-info','Card path & size','Shows the microSD file path (like GT/00000007/M00/00252.BMP) and 24-bit color image size.'],
      ['@frame','Motion replay','Switch to Motion replay to watch what moved before and after this snapshot!'],
      ['@detail','All readings','Check all the other sensor numbers from this exact same second.'],
    ],
    remove: [
      ['.capture-buttons [data-act="return"],[data-act="cancelDelete"]','Cancel (keep safe!)','Go right back to your clues without deleting a single file!'],
      ['@askDelete:finding','Delete finding','Deletes ONLY this one practice clue while keeping your hunt log and every other clue safe!'],
      ['@askDelete:hunt,@confirm','Delete hunt','Removes the entire hunt session and all of its findings.'],
    ],
    tuner: [
      ['.frequency','Tune frequency','Tap the left and right arrows to step frequencies manually and stop auto-sweep.'],
      ['@scan','Scan word','Picks a random spooky word from a built-in list just for fun — it never hears real voices!'],
      ['@sweep','Auto sweep','Picks a new list word every few seconds. Tap again to stop.'],
      ['@log','Word log','Peek at the last four words picked by the toy tuner.'],
    ],
    log: [['ol','Word log','Shows the last four toy words and frequencies. Tap Scan word in the tuner to try it!']],
    evidence: [
      ['.selected-photo','Zoomed snapshot','Check your latest Trap Cam, Music Box, or optional Tripwire test snapshot!'],
      ['.filmstrip','4 recent frames','Tap any of the 4 thumbnails to inspect it up close.'],
      ...recording,
      ['.file-counts','Practice counts','Counts WAV clips and optional tripwire practice crossings in this browser tab.'],
    ],
  };
  const common = [
    ['@spike','Test spike','Fires a fun 3.5-second practice burst so you can watch the meters and light bars jump!'],
    ['@setup','Capture options','Choose what to save and set a timer for your 4 built-in sensors.'],
    ['@sessions','Review hunts','Open saved hunts or click Open Tab5 SD folder to inspect your real microSD card on a computer!'],
    ['@night','Red Night-Watch','Tap the moon for dim red night-vision colors so dark hallways never dazzle your eyes!'],
    ['@lock','Rotation padlock','Lock screen rotation! On your real Tab5, always lock the padlock BEFORE laying it flat on a floor or step.'],
    ['.gear','7 detective tools','Switch between Home, PKE Meter, EVP Lab, Music Box, Trap Cam, RF & Drain, and Optional Port A!'],
    ['@home','Back to Home','Return to your main 4-sensor Home dashboard.'],
    ['@return','Back to Findings','Return to your clue list right where you left off!'],
    ['@close','Close','Close this panel and return to your tool.'],
  ];

  function helpItems(root, s) {
    const key = s.panel || s.captureView || s.tool;
    const parent = root.querySelector('.overlay') || root.querySelector('.console');
    const result = [];
    const used = new Set();
    for (const [query,title,body] of [...(topics[key] || []),...common]) {
      const [name,value] = query.slice(1).split(':');
      const selector = query[0]==='@' ? '[data-act="'+name+'"]'+(value?'[data-value="'+value+'"]':'') : query;
      const target = parent.querySelector(selector);
      if (!target || used.has(target) || !target.getClientRects().length) continue;
      used.add(target);
      let text=body;
      if (s.run?.camera && key==='results' && query==='.filter-bar')
        text='Tap Starred to see your bookmarked clues, or tap All to show every motion clue!';
      if (s.webcam && key==='setup' && query==='.setup-status')
        text='Saves motion %, room brightness, and 24×14 grids. Color motion clips stay in browser memory only, and the microphone stays off.';
      if (key==='detail' && s.run?.camera && query==='.reading-grid > div:first-child')
        text='Check how much of the view moved (%) and the room brightness! 0 means calm, and a dash (–) means no data.';
      result.push({target,title,body:text});
    }
    return result;
  }

  function createHelp(root, s, cue) {
    const guide = Ghost.createGuide();
    const popup = document.createElement('section');
    popup.className = 'help-layer';
    popup.setAttribute('role','dialog');
    popup.setAttribute('aria-modal','true');
    let index = 0, view = '', guideOpen = false;
    const key = () => s.tool+'-'+s.captureView+'-'+s.panel+'-'+s.asleep;

    function open(isGuide) {
      guideOpen=isGuide;
      popup.setAttribute('aria-label',guideOpen?'How to use your Tab5':'Screen help');
      if (!s.helpOpen) view=key();
      s.helpOpen=true;
      const parent=root.querySelector('.overlay') || root.querySelector('.console');
      parent.inert=true;
      if (!popup.isConnected) root.append(popup);
    }

    function close(focus=true) {
      if (!s.helpOpen) return;
      s.helpOpen=false;
      popup.remove();
      const parent=root.querySelector('.overlay') || root.querySelector('.console');
      parent.inert=false;
      if (focus) parent.querySelector(guideOpen?'.how-key':'.help-key')?.focus({preventScroll:true});
    }

    function renderGuide() {
      open(true);
      popup.innerHTML=guide.render();
      const focus=guide.topicsOpen ? popup.querySelectorAll('[data-page]')[guide.topic] : popup.querySelector('[data-tip="next"]');
      focus.focus({preventScroll:true});
    }

    function showGuide() {
      guide.move('hunt');
      renderGuide();
    }

    function show(n=0) {
      const items=helpItems(root,s);
      if (!items.length) { close(); return; }
      open(false);
      index=Math.max(0,Math.min(n,items.length-1));
      const item=items[index];
      const bounds=root.getBoundingClientRect();
      const target=item.target.getBoundingClientRect();
      const scale=root.offsetWidth / bounds.width;
      const rect={x:(target.left-bounds.left)*scale,y:(target.top-bounds.top)*scale,w:target.width*scale,h:target.height*scale};
      popup.innerHTML=`<div class="spotlight" aria-hidden="true" style="left:${rect.x}px;top:${rect.y}px;width:${rect.w}px;height:${rect.h}px"></div>
        <div class="help-pop">
          <header>${icon('help')}Help <span>${two(index+1)} / ${two(items.length)}</span>
            <button data-tip="exit" aria-label="Close help">${icon('close')}</button></header>
          <select aria-label="Select a help topic">${items.map(({title},i)=>`<option value="${i}" ${index===i?'selected':''}>${title}</option>`).join('')}</select>
          <p aria-live="polite">${item.body}</p>
          <footer><button data-tip="back" class="pad" ${index===0?'disabled':''}>${icon('left')}Back</button>
            <button data-tip="next" class="pad primary">${index+1===items.length?'Done':'Next'}${icon('right')}</button></footer>
        </div>`;
      const box=popup.querySelector('.help-pop');
      const width=root.offsetWidth, height=root.offsetHeight, pad=17;
      const east=width-rect.x-rect.w-2*pad, west=rect.x-2*pad;
      const north=rect.y-2*pad, south=height-rect.y-rect.h-2*pad;
      if (Math.max(north,south)<box.offsetHeight && Math.max(east,west)<box.offsetWidth) {
        if (Math.max(east,west)>=371) {
          box.style.width=Math.floor(Math.max(east,west))+'px';
          box.classList.add('compact');
        } else {
          box.style.width=Math.min(width-2*pad,1060)+'px';
          box.classList.add('wide');
        }
      }
      const w=box.offsetWidth,h=box.offsetHeight;
      const center=(x,max) => Math.max(pad,Math.min(x,max-pad));
      let left=center(rect.x+(rect.w-w)/2,width-w), top=center(rect.y+(rect.h-h)/2,height-h);
      if (south>=h) top=rect.y+rect.h+pad;
      else if (north>=h) top=rect.y-h-pad;
      else if (east>=w) left=rect.x+rect.w+pad;
      else if (west>=w) left=rect.x-w-pad;
      else top=rect.y+rect.h/2>height/2?pad:height-h-pad;
      box.style.left=left+'px';
      box.style.top=top+'px';
      popup.querySelector('[data-tip="next"]').focus({ preventScroll:true });
    }

    function move(action,page) {
      if (guideOpen) {
        if (guide.move(action,page)) renderGuide();
        else close();
      } else {
        const next=index+(action==='next'?1:-1);
        if (next>=popup.querySelector('select').options.length) close();
        else show(next);
      }
      cue('select');
    }

    popup.addEventListener('click',e=>{
      e.stopPropagation();
      const button=e.target.closest('button');
      const name=button?.dataset.tip;
      if (name==='exit' || e.target===popup) close();
      else if (name) move(name,button.dataset.page);
    });
    popup.addEventListener('change',e=>{
      const select=e.target;
      if (select.nodeName==='SELECT') show(Number(select.value));
    });
    popup.addEventListener('focusin',e=>{
      if (e.target.hasAttribute('data-page')) guide.topic=Number(e.target.dataset.page);
    });

    function keydown(e) {
      if (!s.helpOpen) return false;
      if (guideOpen && ['r','f'].includes(e.key.toLowerCase())) return false;
      if (e.key==='Escape' || e.key==='?') close();
      else if (e.key==='Tab') {
        const controls=[...popup.querySelectorAll('select,button:enabled')];
        const start=controls.indexOf(document.activeElement);
        controls[(start+controls.length+(e.shiftKey?-1:1))%controls.length].focus({preventScroll:true});
      } else if (e.target.nodeName==='SELECT') return true;
      else if (guideOpen && guide.topicsOpen && e.key.startsWith('Arrow')) {
        const pages = popup.querySelectorAll('[data-page]');
        if (e.target.hasAttribute('data-page')) {
          const row = s.portrait ? 2 : 3;
          const delta = { ArrowUp: -row, ArrowDown: row, ArrowLeft: -1, ArrowRight: 1 }[e.key];
          const target = Number(e.target.dataset.page) + delta;
          if (target >= 0 && pages[target]) pages[target].focus({ preventScroll: true });
          else if (e.key === 'ArrowUp') popup.querySelector('header button:enabled')?.focus({ preventScroll: true });
        } else {
          const head = [...popup.querySelectorAll('header button:enabled')];
          const i = head.indexOf(e.target);
          if (e.key === 'ArrowDown') (pages[guide.topic] || pages[0])?.focus({ preventScroll: true });
          else if (e.key === 'ArrowUp') pages[pages.length - 1]?.focus({ preventScroll: true });
          else if (i >= 0) {
            const step = e.key === 'ArrowLeft' ? -1 : 1;
            head[(i + head.length + step) % head.length]?.focus({ preventScroll: true });
          }
        }
      } else if (e.key==='ArrowRight') move('next');
      else if (e.key==='ArrowLeft') move('back');
      else return true;
      e.preventDefault();
      return true;
    }

    return { show,showGuide,close,keydown,
      resetGuide: guide.reset,
      get guideOpen() { return guideOpen && s.helpOpen; },
      refresh() {
        if (!s.helpOpen) return;
        if (view!==key()) close();
        else if (guideOpen) renderGuide();
        else show(index);
      },
    };
  }

  Object.assign(Ghost,{createHelp,helpItems});
})();
