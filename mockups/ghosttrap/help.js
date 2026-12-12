'use strict';

(() => {
  const { icon, two } = Ghost;
  const recording = [
    ['.playback','Play a clip','Select Play for normal speed. Select 0.5× for half speed. Select Reverse to play backward. Select the same button to stop.'],
  ];
  const timer = [
    ['@unlimited','Until I stop','Select this button to turn off the timer. Capture opens a new log every eight hours.'],
    ['@timer','Set timer','Set the hours and minutes. Select Use timer. Then start Capture.'],
  ];
  const meters = [
    ['.scope-trace,.home-plot','Signal history','Read the last eight seconds from left to right. The dot shows the latest reading. The gold line marks a spike.'],
    ['.arc','Peak dial','The colored arc shows the present level. The white line marks the highest level.'],
    ['.meter-display','Field meter','Read the large digits for the present level. The orange line marks the highest level.'],
    ['.readout','Signal level','The meter combines changes from several sensors. More lights mean a larger change. Peak shows the highest reading.'],
    ['.sensor-row:nth-child(1)','Sound','The microphones measure sound. A higher line means louder sound. Open EVP Lab to listen to a test clip.'],
    ['.sensor-row:nth-child(2)','Vibration','The tablet measures small movements in mg. A tap can raise the line. Open Music Box to test a tap.'],
    ['.sensor-row:nth-child(3)','Motion','The camera checks for image changes. The percentage shows how much changed. Open Trap Cam to see the movement.'],
    ['.sensor-row:nth-child(4)','Radio','A higher line means a larger change in Wi-Fi signal strength. Open RF & Drain to check the radio.'],
  ];
  const topics = {
    home: [
      ['@start','Arm all sensors','Set the tablet on a stable surface. Point the camera at a lit area. Select Arm all sensors to start the simulation.'],
      ...timer,
      ['@setup','Options','Check power, time, and storage. Choose clips, image files, or a dim screen. Capture uses simulated data from Home.'],
      ['@demo','Night demo','Open an example from 10 p.m. to 6 a.m. Select a time to see what changed.'],
      ['.last-run','Last capture','Open the latest session. If the list is empty, try Night demo.'],
      ...meters,
      ['.home-stat','Device readings','Read power, chip temperature, radio counts, and card status here. BLE means Bluetooth Low Energy.'],
    ],
    pke: [
      ...meters,
      ['@hold','Hold and resume','Select Hold to freeze the meter. Select Resume to see new readings.'],
      ['@zero','Zero','Set a new starting level. The meter measures changes from that level.'],
      ['@clicks','Geiger clicks','Turn on Sound. Select Geiger. The clicks get faster as the signal rises.'],
      ['@tuner','Spirit box','Open the radio tuner to select words from a list. The words stay out of the capture log.'],
    ],
    evp: [
      ['.waterfall','Sound display','The top half shows the left microphone. The bottom half shows the right microphone. Brighter marks mean stronger sound.'],
      ['.balance','Balance','The marker moves toward the louder microphone. A centered marker means both sides have similar levels.'],
      ['.mic-status','Sound level','Read the relative level in dB. Spike shows the change above the starting level.'],
      ['@headphones','Output','Switch between speaker and headphone modes in the simulation.'],
      ['@record','Record five seconds','Select Record. Select Stop recording to finish early. The preview uses a test sound.'],
      ['.clip-status','Clip time','Read the length of the latest clip. During playback, the number shows your position.'],
      ...recording,
      ['@boost','Headphone boost','Select Headphones first. Select Boost for a louder test clip.'],
    ],
    music: [
      ['.vibration-plot','Vibration graph','The line shows tablet movement. The dashed line shows the trigger level.'],
      ['.metric-row','Read the numbers','Now shows the present vibration. Peak shows the highest reading. Triggers counts the times the level reached the limit.'],
      ['.thresholds','Set the trigger','Select Light for small taps. Select Heavy for strong taps. Medium is between the two.'],
      ['@arm','Arm Music Box','Select Arm music box. Wait three seconds. A strong vibration starts the chime and saves a test frame.'],
      ['@step','Test step','Arm Music Box first. Select Test step to simulate a vibration.'],
      ['@chime','Test chime','Turn on Sound. Select Test chime to hear the alert.'],
      ['@peak','Reset peak','Clear the peak and trigger count. The tablet sets a new starting level.'],
    ],
    camera: [
      ['.viewfinder','Motion grid','Bright cells show where the image changed. The percentage shows how much changed. A light switch can change the whole image.'],
      ['@webcam','Use camera','Ask everyone first. Start a local camera test. Select Stop camera to release the camera.'],
      ['@setup','Camera capture','First select Use camera. Then select Capture to save real motion grids with times. Otherwise, Capture uses the simulation.'],
      ['@filter:0','Motion trail','Follow the bright cells to see where the image changed. Older marks fade.'],
      ['@filter:1','Motion only','Show changes in black and white. This view hides the camera image.'],
      ['@filter:2','Red night','Use red marks in dim light. The camera still needs light to see movement.'],
      ['@filter:3','Thermal','This example uses a simulated Port A sensor. The built-in camera cannot measure heat.'],
      ['@filter:4','Live view','Select Use camera first. Live view shows the picture on the screen. The preview does not store camera pictures.'],
      ['@snap','Keep a frame','Save a test frame or the recent change grids in memory. A reload clears these files.'],
      ['@motion','Arm trap','Arm Trap Cam to keep a change grid at 20% motion. This control works while Trap Cam is open.'],
      ['@move','Test motion','Send a test pattern across the grid. Stop the local camera first.'],
      ['.filmstrip','Recent frames','Select a frame to inspect the changes. The four slots keep the latest frames.'],
      ['@evidence','Files','Open the latest tool files. For saved Capture sessions, select Review.'],
    ],
    rf: [
      ['.radar-plot','Radio history','The line shows changes in signal strength. Wi-Fi counts networks. BLE counts nearby Bluetooth Low Energy devices.'],
      ['@baseline','Lock baseline','Select this button to set the starting signal level. The graph shows the change from this level.'],
      ['@antenna','Antenna','Switch the simulated antenna. Set the baseline again after the change.'],
      ['@rescan','Rescan','Update the Wi-Fi and Bluetooth counts. The preview does not scan your network.'],
      ['.instrument-panel canvas:first-of-type','Power drain','The tablet uses power in milliwatts. The plus sign shows extra power above the starting level.'],
      ['.instrument-panel canvas:last-of-type','Chip temperature','Read the temperature inside the tablet. The room can have a different temperature.'],
    ],
    port: [
      ['@sim','Bench sim','Turn on test data for an optional sensor. Select the same button to disconnect.'],
      ['@connect','Connect','Try a simulated connection. A real tablet needs a compatible sensor on Port A.'],
      ['@module:0','EMF meter','Read the magnetic field on three axes. The magnetic sensor is an optional part.'],
      ['@tare','Zero magnetic field','Keep the sensor still. Select Zero to measure changes from the present field.'],
      ['@module:1','Thermal sensor','Look at the temperature grid. The colors show the cooler and warmer parts of the test grid.'],
      ['@overlay','Overlay','Switch the thermal test layer on or off.'],
      ['@thermalCam','Open Trap Cam','Show the thermal grid on the Trap Cam screen.'],
      ['@module:2','Tripwire','Use a distance sensor to watch a fixed gap. Base shows the original distance. Range shows the current distance.'],
      ['@wire','Arm tripwire','Select Arm tripwire to set the distance. Use Test spike to simulate a crossing.'],
    ],
    setup: [
      ['@start','Start Capture','Check the active sensors. Select Start to begin. Capture stays silent. Select Stop and review to finish early.'],
      ...timer,
      ['.inputs','Active sensors','All listed sensors run together. Select a sensor on Port A before setup to add an optional input.'],
      ['.sensitivity','Motion trigger','Select the smallest change to save. At 5%, a small movement can start a replay. At 20%, more must change.'],
      ['@audio','Save sound clips','Turn on Save sound clips before Capture. In Review, select Play sound to hear a test clip. With clips off, you still get sound levels.'],
      ['@frames','Save images','Turn on Save images before Capture. In Review, select View image to see a test image. Motion replay also works with images off.'],
      ['@dim','Auto dim','After 30 seconds, the display goes dark. Capture continues. Tap the screen to wake the display.'],
      ['.setup-status','Device checks','Check the power supply, clock, and storage before a long session. The browser stores sessions locally.'],
      ['@demo','Night demo','Open an eight-hour example with your selected options. This example always runs from 10 p.m. to 6 a.m.'],
    ],
    timer: [
      ['.timer-unit:first-child','Hours','Select plus or minus to change the hours. The longest timer is 24 hours.'],
      ['.timer-unit:last-child','Minutes','Select plus or minus to change the minutes. The shortest timer is one minute.'],
      ['.durations','Quick times','Select a time to replace both numbers. Choose 8 h for an overnight test.'],
      ['@setTime','Use timer','Keep the time and return to the previous screen. Arm the sensors when you are ready.'],
      ['@cancelTime','Cancel','Return without changing the timer.'],
    ],
    live: [
      ['.dim-screen span:last-child','Wake the screen','Tap the dark area to show the readings. The sensors keep running while the screen is dark.'],
      ['.elapsed,.camera-active .live-summary','Capture time','Elapsed shows how long the sensors have run. A timer stops Capture automatically. Without a timer, stop Capture yourself.'],
      ['.live-summary','Findings','Check the count and the latest time. Capture groups changes that happen close together.'],
      ['.live-readings,.camera-active .frame-grid','Activity','Watch for a change. The log keeps readings even when no sensor reaches its trigger level.'],
      ['@sleep','Dim screen','Select Dim screen to darken the display. Tap to wake the display. Keep the browser tab visible.'],
      ['@spike','Test spike','Add a marked test change. The next log entry saves the change.'],
      ['@markMoment','Mark time','Keep the current moment for review. Wait eight seconds between findings.'],
      ['@forward','Preview the rest','Fill the rest of the test with simulated readings. Then open the findings.'],
      ['@finish','Stop and review','Finish the log. Select a time to see which sensors changed.'],
    ],
    list: [
      ['.session-item,.session-items h3','Capture sessions','Select a session by date and time. Each row shows how long the session ran and how many findings it contains.'],
      ['@import','Open log','Select the ZIP file from Export. You can also select session.json.'],
      ['@evidence','Tool files','See the latest manual test frames and sound clip. Reloading clears these temporary files.'],
      ['@demo','Night demo','Review an eight-hour test with sound clips, images, and change grids.'],
      ['@setup','New capture','Check the options and start another session.'],
    ],
    results: [
      ['.filter-bar','Filter findings','Select 2+ sensors for changes that happened together. Select Starred for saved choices. Select All to clear the filter.'],
      ['.timeline','Time line','Select a diamond to jump to that time. The highlighted diamond marks your selection. Orange gaps mean missing readings.'],
      ['.findings-list','Findings by time','Select a row. The readings and graphs change to that time. Scroll to see more rows.'],
      ['.event-lines','Read the traces','The center line marks the finding. Read up to eight seconds on either side. A sensor change cannot tell you the cause.'],
      ['@frame','Motion replay','Select Motion replay to see how the image changed over time. Bright cells show more change.'],
      ['@image','View image','Open the test image for this finding. The browser uses a gray grid to show the changes.'],
      ['@detail','All readings','Read every saved level for one second. Use the time buttons to check nearby seconds.'],
      ['@listen','Play sound','Select Play sound to hear the test clip. To end the clip early, select Stop sound.'],
      ['@bookmark','Star','Mark a finding to find it again. Select Starred in the list of filters to see your choices.'],
      ['.event-actions','Previous and next','Select Prev or Next to move through the filtered findings.'],
      ['@download','Export','Keep a ZIP file with the session, readings, findings, and any selected test media. Open the ZIP again with Open log.'],
      ['@remove','Delete','Open the confirmation screen. Check the date and time before you delete a session.'],
      ['@sessions','Sessions','Return to the list of captures.'],
    ],
    detail: [
      ['.reading-date','Time','This date and time belong to the selected second.'],
      ['.reading-grid > div:first-child','Levels','Read the values for this second. A dash means no reading. The power and temperature values refer to the tablet.'],
      ['.capture-buttons','Move through time','Select minus to go back. Select plus to go forward. Each button moves one second or one minute.'],
    ],
    frame: [
      ['.frame-grid','Motion replay','Bright cells show changes. Watch where they appear and fade. The grid cannot identify what moved.'],
      ['.frame-info','Reading time','Zero marks the trigger. A minus sign means before the trigger. A plus sign means after the trigger.'],
      ['.frame-controls','Inspect the change','Select Before, At trigger, or After to freeze a frame. Pause holds the current frame. Replay starts the motion again.'],
    ],
    image: [
      ['.frame-grid','Test image','The gray grid shows changes at the time of the finding. Brighter squares show more change.'],
      ['.frame-info','Image file','Check the time and image format. Export the session to keep the image file.'],
      ['@frame','Motion replay','Check the changes before and after the finding.'],
      ['@detail','All readings','See the sensor levels for the same second.'],
    ],
    remove: [
      ['.capture-buttons [data-act="return"]','Keep session','Return to the findings without deleting the log.'],
      ['@confirm','Delete session','Remove this session from the browser. Export first if you want a copy.'],
    ],
    tuner: [
      ['.frequency','Tune the radio','Select the arrows to change the displayed frequency. Manual tuning stops the automatic sweep.'],
      ['@scan','Scan word','Select a word from the test list. The radio does not receive a real voice.'],
      ['@sweep','Auto sweep','Select a new word every few seconds. Select the button again to stop.'],
      ['@log','Word log','Show the last four words and the time of each scan.'],
    ],
    log: [['ol','Word log','Read the time, word, and test frequency in each row. Use Scan word to add the first entry.']],
    evidence: [
      ['.selected-photo','Selected frame','Inspect the saved test frame or the local change grid. The time appears below the display.'],
      ['.filmstrip','Recent frames','Select a frame to see it at full size. The latest frame is first.'],
      ...recording,
      ['.file-counts','File counts','WAV counts sound recordings. Crossings counts tripwire tests. A reload clears the tool files.'],
    ],
  };
  const common = [
    ['@spike','Test spike','Apply a short test signal to the sensors. Watch the new readings.'],
    ['@setup','Capture','Set the time and recording options for all available sensors.'],
    ['@sessions','Review','Open saved captures. Use Tool files to see the latest manual recording or test frame.'],
    ['@night','Night colors','Select the moon for red controls. Select the sun to restore the normal colors.'],
    ['@lock','Orientation lock','Lock the screen direction. Unlock the screen before you rotate the display.'],
    ['.gear','Tools','Select Home for Capture. Select a tool for its controls. Each screen has its own Help button.'],
    ['@home','Tools','Leave this screen and return to your instrument.'],
    ['@return','Findings','Return to the list without losing the selected finding.'],
    ['@close','Close','Return to the previous screen.'],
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
        text='Select Starred to see your choices. Select All to show every motion finding.';
      if (s.webcam && key==='setup' && query==='.setup-status')
        text='Only motion and brightness enter the log. The test stores no pictures or sound. Keep the browser tab visible.';
      if (key==='detail' && s.run?.camera && query==='.reading-grid > div:first-child')
        text='Check the percentage of the image that changed and the brightness. A dash means no reading.';
      result.push({target,title,body:text});
    }
    return result;
  }

  function createHelp(root, s, cue) {
    const pages = Ghost.guidePages.map(page => page.split('\n'));
    const popup = document.createElement('section');
    popup.className = 'help-layer';
    popup.setAttribute('role','dialog');
    popup.setAttribute('aria-modal','true');
    let index = 0, view = '', guide = false, topic = 0;
    const key = () => s.tool+'-'+s.captureView+'-'+s.panel+'-'+s.asleep;

    function open(isGuide) {
      guide=isGuide;
      popup.setAttribute('aria-label',guide?'How to use your Tab5':'Screen help');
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
      if (focus) parent.querySelector(guide?'.how-key':'.help-key')?.focus({preventScroll:true});
    }

    function showGuide(n=-1) {
      if (!s.helpOpen) topic=0;
      else if (index>=0) topic=index;
      open(true);
      index=n;
      const last=n===pages.length-1;
      const [title,...lines]=pages[n] || [];
      const content=n<0 ? `
        <p>Pick a topic. For the browser controls, tap Help.</p>
        <div class="guide-topics">${pages.map(([name],i)=>`
          <button class="pad" data-tip="topic" data-page="${i}">
            <span>${two(i+1)}</span>${name}${icon('right')}
          </button>`).join('')}
        </div>` : `
        <div id="guide-page">
          <div class="guide-steps">
            <h3>${title}</h3>
            ${lines.map(line=>`<p>${line}</p>`).join('')}
          </div>
          ${Ghost.guideExample(n)}
        </div>
        <footer>
          <button data-tip="back" class="pad" ${n===0?'disabled':''}>${icon('left')}Back</button>
          <button data-tip="topics" class="pad">${icon('log')}Topics</button>
          <button data-tip="next" class="pad primary" aria-describedby="guide-page">
            ${last?'Done':'Next'}${icon(last?'tick':'right')}
          </button>
        </footer>`;
      popup.innerHTML=`<div class="tab5-guide">
        <header>${icon('grid')}<h2>How to use your Tab5</h2>${n<0?'':`<span>${n+1} / ${pages.length}</span>`}
          <button data-tip="exit" class="pad">${icon('close')}Close</button>
        </header>
        ${content}
      </div>`;
      const focus=n<0 ? popup.querySelectorAll('[data-page]')[topic] : popup.querySelector('[data-tip="next"]');
      focus.focus({preventScroll:true});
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

    function step(delta) {
      const next=index+delta;
      if (guide && index<0) return;
      if (next >= (guide?pages.length:popup.querySelector('select').options.length)) close();
      else if (guide) showGuide(Math.max(0,next));
      else show(next);
      cue('select');
    }

    popup.addEventListener('click',e=>{
      e.stopPropagation();
      const button=e.target.closest('button');
      const name=button?.dataset.tip;
      if (name==='exit' || e.target===popup) close();
      if (name==='topic' || name==='topics') {
        showGuide(name==='topic'?Number(button.dataset.page):-1);
        cue('select');
      }
      if (name==='next') step(1);
      if (name==='back') step(-1);
    });
    popup.addEventListener('change',e=>{
      const select=e.target;
      if (select.nodeName==='SELECT') show(Number(select.value));
    });
    popup.addEventListener('focusin',e=>{
      if (e.target.hasAttribute('data-page')) topic=Number(e.target.dataset.page);
    });

    function keydown(e) {
      if (!s.helpOpen) return false;
      if (guide && ['r','f'].includes(e.key.toLowerCase())) return false;
      if (e.key==='Escape' || e.key==='?') close();
      else if (e.key==='Tab') {
        const controls=[...popup.querySelectorAll('select,button:enabled')];
        const start=controls.indexOf(document.activeElement);
        controls[(start+controls.length+(e.shiftKey?-1:1))%controls.length].focus({preventScroll:true});
      } else if (e.target.nodeName==='SELECT') return true;
      else if (guide && index<0 && e.key.startsWith('Arrow')) {
        const row=s.portrait?2:3;
        const move={ArrowUp:-row,ArrowDown:row,ArrowLeft:-1,ArrowRight:1}[e.key];
        const target=Number(e.target.dataset.page)+move;
        popup.querySelectorAll('[data-page]')[target]?.focus({preventScroll:true});
      } else if (e.key==='ArrowRight') step(1);
      else if (e.key==='ArrowLeft') step(-1);
      else return true;
      e.preventDefault();
      return true;
    }

    return { show,showGuide,close,keydown,
      get guideOpen() { return guide && s.helpOpen; },
      refresh() {
        if (!s.helpOpen) return;
        if (view!==key()) close();
        else if (guide) showGuide(index);
        else show(index);
      },
    };
  }

  Object.assign(Ghost,{createHelp,helpItems});
})();
