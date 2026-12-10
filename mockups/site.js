/* DonniesTab5 Showcase Studio & Interactive Hardware Bezel Controller */

(function () {
  "use strict";

  const CHASSIS_NATIVE_WIDTH = 1352;
  const CHASSIS_NATIVE_HEIGHT = 784;
  const DISPLAY_NATIVE_WIDTH = 1280;

  /**
   * All 6 pure hardware capability 1280x720 M5Stack Tab5 mockup screens,
   * cross-checked against docs/tab5-spec.md with fun no-code project ideas.
   */
  const SCREENS = [
    {
      id: "home",
      file: "home.html",
      tabLabel: "Mission control",
      title: "Explorer mission control launcher",
      tryPrompt:
        "Tap any of the five capability cards inside the 1280×720 screen to jump straight into a live sensor playground and watch this studio sync automatically.",
      buildIdeas:
        "Turn the tablet into a spaceship bridge controller, a smart bedside alarm clock with custom chimes, a secret clubhouse command deck, or a two-player trivia game scoreboard.",
      hardwareSummary: "ESP32-P4 + ESP32-C6, 5-inch 1280×720 MIPI-DSI touch, RX8130CE RTC, INA226",
      pins: ["dual-mcu", "csi-camera", "usbc"],
      chips: [
        {
          name: "5-inch 1280×720 MIPI-DSI IPS & multi-touch",
          role: "2-lane MIPI-DSI display (ILI9881C / ST7123) with 5-point capacitive touch and bright PWM backlight"
        },
        {
          name: "ESP32-P4 + ESP32-C6 dual-chip brain",
          role: "Dual-core 360 MHz main processor (32 MB PSRAM, 16 MB Flash) teamed up with Wi-Fi 6 and Bluetooth 5"
        },
        {
          name: "Epson RX8130CE clock & TI INA226 battery gauge",
          role: "Supercap-backed real-time wall clock (0x32) and live battery voltage and current monitor (0x41)"
        }
      ]
    },
    {
      id: "imu-lab",
      file: "imu-lab.html",
      tabLabel: "Motion physics",
      title: "Gyroscope and accelerometer physics lab",
      tryPrompt:
        "Drag inside the 3D attitude arena, slide the pitch and roll controls, or press Shake to bounce the gravity marble and spike the motion gauges.",
      buildIdeas:
        "Invent tilt-controlled marble labyrinth games, a space asteroid dodger you steer like a racing wheel, a digital bubble level for building forts, or a shake-to-roll board-game dice box.",
      hardwareSummary: "Bosch BMI270 6-axis IMU (I2C0 0x68), ESP32-P4 2D-DMA & 32 MB PSRAM",
      pins: ["bmi270"],
      chips: [
        {
          name: "Bosch BMI270 6-axis motion sensor (0x68)",
          role: "3-axis accelerometer (±2g to ±16g tilt and shake sensing) plus 3-axis gyroscope (±125 to ±2000 deg/s spin)"
        },
        {
          name: "ESP32-P4 graphics engine & 32 MB PSRAM",
          role: "Drives smooth 3D horizon rotation, live X/Y/Z motion graphs, and bouncy marble arena physics"
        }
      ]
    },
    {
      id: "wireless-radar",
      file: "wireless-radar.html",
      tabLabel: "Wireless radar",
      title: "Wi-Fi 6 and Bluetooth BLE 5 radar",
      tryPrompt:
        "Switch between nearby 2.4 GHz Wi-Fi 6 networks and Bluetooth beacons, check the signal strength bars, and press Scan again for a fresh radar sweep.",
      buildIdeas:
        "Create a hot-and-cold Bluetooth treasure hunt radar to track down a hidden beacon in the house, a room-to-room secret messenger, or a home Wi-Fi signal strength explorer.",
      hardwareSummary: "ESP32-C6-MINI-1U wireless module, 2.4 GHz Wi-Fi 6, BLE 5, 3D/MMCX antenna switch",
      pins: ["dual-mcu"],
      chips: [
        {
          name: "ESP32-C6-MINI-1U wireless co-processor",
          role: "2.4 GHz Wi-Fi 6, Bluetooth 5 LE, and Thread/Zigbee radio module connected over high-speed 4-bit SDIO"
        },
        {
          name: "Switchable 3D & MMCX antenna path",
          role: "Built-in 3D internal antenna with software switch (PI4IOE1) to use an external booster antenna"
        }
      ]
    },
    {
      id: "camera-studio",
      file: "camera-studio.html",
      tabLabel: "Camera studio",
      title: "2MP camera viewfinder and kid filter studio",
      tryPrompt:
        "Tap through Normal HD, Thermal, Cyber edge, Pixel-bot, and Night-vision camera modes, then press the shutter to save snapshots to the memory card strip.",
      buildIdeas:
        "Build a secret-agent night-vision scope, a comic-book photo booth with funny visual filters, a stop-motion LEGO movie maker, or a motion-activated clubhouse door camera.",
      hardwareSummary: "SmartSens SC2356 2MP MIPI-CSI camera (0x36), ESP32-P4 ISP, MicroSD slot",
      pins: ["csi-camera", "microsd"],
      chips: [
        {
          name: "SmartSens SC2356 2MP front camera (0x36)",
          role: "1600×1200 CMOS camera sensor streaming 1280×720 HD video straight over the high-speed MIPI-CSI lane"
        },
        {
          name: "ESP32-P4 image processor & MicroSD slot",
          role: "Applies real-time color filters to live camera frames and saves captured photos onto a MicroSD card"
        }
      ]
    },
    {
      id: "sound-lab",
      file: "sound-lab.html",
      tabLabel: "Sound synth",
      title: "Dual-mic spectrum and speaker synth soundboard",
      tryPrompt:
        "Play notes on the 8-key touch synth piano and four arcade sound FX pads for real synthesized audio while watching the stereo waves and rainbow spectrum bars.",
      buildIdeas:
        "Make a beatbox drum pad and laser sound-effects board, a voice-reactive rainbow music visualizer, a clap-triggered game buzzer, or a pocket touch synthesizer with headphones.",
      hardwareSummary: "ES7210 dual-mic array (0x40), ES8388 audio codec (0x10), NS4150B 1W speaker, 3.5 mm jack",
      pins: ["dual-mics", "speaker"],
      chips: [
        {
          name: "Everest ES7210 dual-microphone array (0x40)",
          role: "Two front microphones with echo cancellation capturing stereo waveforms, 32-band spectrum, and claps"
        },
        {
          name: "Everest ES8388 audio & NS4150B 1W speaker",
          role: "Hi-Fi stereo sound chip driving the built-in 1W speaker and auto-detected 3.5 mm headphone jack"
        }
      ]
    },
    {
      id: "hardware-deck",
      file: "hardware-deck.html",
      tabLabel: "Hardware deck",
      title: "Multi-touch, power, RTC, storage, and expansion deck",
      tryPrompt:
        "Paint glowing trails on the five-finger touch pad, run the stopwatch, inspect battery power and MicroSD storage, and flip the USB-A and Grove expansion switches.",
      buildIdeas:
        "Design a five-finger neon glow-art studio, a 0.1-second race stopwatch for toy car tracks, a live battery dashboard, or plug-in inventions with USB gamepads and snap-on Grove sensors.",
      hardwareSummary: "5-pt touch, INA226 + IP2326 battery, RX8130CE RTC, MicroSD, USB-A Host, Grove & RS-485",
      pins: ["usbc", "usba", "microsd", "grove"],
      chips: [
        {
          name: "TI INA226 power monitor & IP2326 charger",
          role: "Tracks live voltage, current, and remaining charge on the removable NP-F550 7.4V 2000 mAh battery pack"
        },
        {
          name: "Epson RX8130CE clock & 4-bit MicroSD slot",
          role: "Supercapacitor-backed calendar clock and stopwatch paired with removable MicroSD storage"
        },
        {
          name: "USB-A Host, Grove HY2.0-4P & RS-485 ports",
          role: "Full-size USB-A port for keyboards or controllers plus plug-and-play Grove sensor and expansion ports"
        }
      ]
    }
  ];

  /**
   * All 9 toggleable M5Stack Tab5 physical hardware callout pins around the bezel.
   */
  const HARDWARE_PINS = [
    {
      id: "dual-mics",
      label: "Dual ES7210 mics",
      edge: "top",
      leftPercent: 20,
      detailTitle: "Front dual-microphone array (ES7210 AEC)",
      detailBody:
        "Two front acoustic microphones wired to the Everest ES7210 stereo capture chip for live sound-wave visualizers, 32-band rainbow spectrum analyzers, and clap games.",
      targetScreen: "sound-lab"
    },
    {
      id: "csi-camera",
      label: "2MP CSI camera",
      edge: "top",
      leftPercent: 50,
      detailTitle: "Front 2MP SmartSens SC2356 MIPI-CSI camera",
      detailBody:
        "1600×1200 front camera feeding the ESP32-P4 image processor for live thermal, night-vision, cyber-edge, and 8-bit robot photo filters.",
      targetScreen: "camera-studio"
    },
    {
      id: "dual-mcu",
      label: "ESP32-P4 + ESP32-C6",
      edge: "top",
      leftPercent: 80,
      detailTitle: "ESP32-P4 + ESP32-C6 dual-processor system",
      detailBody:
        "High-speed dual-core main processor with 32 MB PSRAM teamed up with a dedicated ESP32-C6 wireless chip for Wi-Fi 6 and Bluetooth 5 radar.",
      targetScreen: "wireless-radar"
    },
    {
      id: "usbc",
      label: "USB-C OTG",
      edge: "bottom",
      leftPercent: 9,
      detailTitle: "USB-C 2.0 OTG & fast battery charging",
      detailBody:
        "Powers the tablet, charges the removable 2000 mAh battery pack with live INA226 power monitoring, and connects to a computer over USB-C.",
      targetScreen: "hardware-deck"
    },
    {
      id: "usba",
      label: "USB-A Host",
      edge: "bottom",
      leftPercent: 25,
      detailTitle: "USB-A 2.0 Host port (switched 5V power)",
      detailBody:
        "Full-size USB Type-A port for plugging in keyboards, mice, game controllers, musical MIDI keyboards, or USB thumb drives.",
      targetScreen: "hardware-deck"
    },
    {
      id: "microsd",
      label: "MicroSD",
      edge: "bottom",
      leftPercent: 41,
      detailTitle: "High-speed MicroSD memory card slot",
      detailBody:
        "Removable MicroSD slot for storing camera snapshots, sound effects, high scores, and drawings.",
      targetScreen: "camera-studio"
    },
    {
      id: "bmi270",
      label: "BMI270 IMU",
      edge: "bottom",
      leftPercent: 58,
      detailTitle: "Bosch BMI270 6-axis gyro & accelerometer",
      detailBody:
        "Onboard motion sensor measuring 3D tilt, gravity direction, rotation speed, and shake gestures for physical tilt games.",
      targetScreen: "imu-lab"
    },
    {
      id: "speaker",
      label: "1W speaker",
      edge: "bottom",
      leftPercent: 75,
      detailTitle: "NS4150B 1W speaker, ES8388 audio & 3.5 mm jack",
      detailBody:
        "Stereo audio synthesizer chip driving the built-in 1W speaker and an auto-detected 3.5 mm headphone jack for music and arcade sound effects.",
      targetScreen: "sound-lab"
    },
    {
      id: "grove",
      label: "Grove port",
      edge: "bottom",
      leftPercent: 91,
      detailTitle: "Grove HY2.0-4P & M5-Bus sensor expansion",
      detailBody:
        "Plug-and-play Grove connector for snapping on external M5Stack sensors, RGB LED strips, joysticks, distance rangers, and motors.",
      targetScreen: "hardware-deck"
    }
  ];

  const state = {
    view: "device",        // "device" | "grid"
    scaleMode: "fit",      // "fit" | "native"
    pinsVisible: true,
    activeScreenId: "home",
    selectedPinId: null,
    gridHydrated: false
  };

  // DOM references
  const dom = {};

  function cacheDom() {
    dom.viewOptions = Array.from(document.querySelectorAll("[data-view-option]"));
    dom.scaleOptions = Array.from(document.querySelectorAll("[data-scale-option]"));
    dom.scaleControlGroup = document.getElementById("scale-control-group");
    dom.pinSwitch = document.getElementById("pin-visibility-switch");
    dom.standaloneLink = document.getElementById("active-standalone-link");

    dom.tourBar = document.getElementById("tour-bar");
    dom.screenTabsContainer = document.getElementById("screen-tabs");
    dom.tourCounter = document.getElementById("tour-counter");
    dom.prevBtn = document.getElementById("tour-prev-btn");
    dom.nextBtn = document.getElementById("tour-next-btn");

    dom.deviceWorkspace = document.getElementById("device-workspace");
    dom.bezelStage = document.getElementById("bezel-stage");
    dom.bezelPinFrame = document.getElementById("bezel-pin-frame");
    dom.scaleShell = document.getElementById("tab5-scale-shell");
    dom.chassis = document.getElementById("tab5-chassis");
    dom.bezelIframe = document.getElementById("tab5-screen-frame");
    dom.pinsLayer = document.getElementById("hardware-pins-layer");
    dom.scaleReadout = document.getElementById("scale-readout");
    dom.activeFileReadout = document.getElementById("active-file-readout");

    dom.inspectorTitle = document.getElementById("inspector-screen-title");
    dom.inspectorTryCopy = document.getElementById("inspector-try-copy");
    dom.inspectorIdeasCopy = document.getElementById("inspector-ideas-copy");
    dom.chipSpecList = document.getElementById("chip-spec-list");

    dom.pinSpotlight = document.getElementById("pin-spotlight");
    dom.pinSpotlightTitle = document.getElementById("pin-spotlight-title");
    dom.pinSpotlightDesc = document.getElementById("pin-spotlight-desc");
    dom.pinJumpBtn = document.getElementById("pin-jump-btn");

    dom.galleryWorkspace = document.getElementById("gallery-workspace");
    dom.mockupsGrid = document.getElementById("mockups-grid");
  }

  function getScreenById(id) {
    return SCREENS.find((s) => s.id === id) || SCREENS[0];
  }

  function getScreenByFilename(rawName) {
    if (!rawName || typeof rawName !== "string") return null;
    const clean = rawName.split("/").pop().split("?")[0].split("#")[0].trim();
    return SCREENS.find((s) => s.file === clean || `${s.id}.html` === clean) || null;
  }

  function buildScreenTabs() {
    dom.screenTabsContainer.innerHTML = "";
    SCREENS.forEach((screen) => {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "screen-tab";
      btn.setAttribute("role", "tab");
      btn.id = `tab-${screen.id}`;
      btn.dataset.screenId = screen.id;
      btn.setAttribute("aria-selected", String(screen.id === state.activeScreenId));
      btn.textContent = screen.tabLabel;
      btn.addEventListener("click", () => {
        if (state.view !== "device") {
          setView("device");
        }
        setActiveScreen(screen.id, { updateIframe: true });
      });
      dom.screenTabsContainer.appendChild(btn);
    });
  }

  function buildHardwarePins() {
    dom.pinsLayer.innerHTML = "";
    HARDWARE_PINS.forEach((pin) => {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = `hw-pin hw-pin--${pin.edge}`;
      btn.style.left = `${pin.leftPercent}%`;
      btn.dataset.pinId = pin.id;
      btn.setAttribute("aria-pressed", "false");

      const marker = document.createElement("span");
      marker.className = "hw-pin-marker";
      marker.setAttribute("aria-hidden", "true");

      const label = document.createElement("span");
      label.textContent = pin.label;

      btn.appendChild(marker);
      btn.appendChild(label);

      btn.addEventListener("click", () => {
        const nextId = state.selectedPinId === pin.id ? null : pin.id;
        selectHardwarePin(nextId);
      });

      dom.pinsLayer.appendChild(btn);
    });
  }

  function buildGalleryGrid() {
    dom.mockupsGrid.innerHTML = "";
    SCREENS.forEach((screen) => {
      const card = document.createElement("article");
      card.className = "mockup-card";
      card.dataset.cardScreenId = screen.id;

      const previewBtn = document.createElement("button");
      previewBtn.type = "button";
      previewBtn.className = "mockup-preview-btn";
      previewBtn.setAttribute("aria-label", `Load ${screen.title} in Tab5 bezel`);

      const iframe = document.createElement("iframe");
      iframe.className = "mockup-preview-iframe";
      iframe.dataset.src = `screens/${screen.file}`;
      iframe.title = `${screen.title} 1280x720 preview`;
      iframe.setAttribute("tabindex", "-1");
      iframe.setAttribute("loading", "lazy");
      previewBtn.appendChild(iframe);

      previewBtn.addEventListener("click", () => {
        setActiveScreen(screen.id, { updateIframe: true });
        setView("device");
      });

      const body = document.createElement("div");
      body.className = "mockup-card-body";

      const title = document.createElement("h3");
      title.className = "mockup-card-title";
      title.textContent = screen.title;

      const desc = document.createElement("p");
      desc.className = "mockup-card-desc";
      desc.textContent = screen.buildIdeas;

      const hw = document.createElement("p");
      hw.className = "mockup-card-hw";
      const hwStrong = document.createElement("strong");
      hwStrong.textContent = "Tab5 hardware: ";
      hw.appendChild(hwStrong);
      hw.appendChild(document.createTextNode(screen.hardwareSummary));

      const actions = document.createElement("div");
      actions.className = "mockup-card-actions";

      const loadBtn = document.createElement("button");
      loadBtn.type = "button";
      loadBtn.className = "load-bezel-btn";
      loadBtn.textContent = "Load in Tab5 bezel";
      loadBtn.addEventListener("click", () => {
        setActiveScreen(screen.id, { updateIframe: true });
        setView("device");
      });

      const standalone = document.createElement("a");
      standalone.className = "card-standalone-link";
      standalone.href = `screens/${screen.file}`;
      standalone.target = "_blank";
      standalone.rel = "noopener";
      standalone.textContent = "Open standalone ↗";

      actions.appendChild(loadBtn);
      actions.appendChild(standalone);

      body.appendChild(title);
      body.appendChild(desc);
      body.appendChild(hw);
      body.appendChild(actions);

      card.appendChild(previewBtn);
      card.appendChild(body);

      dom.mockupsGrid.appendChild(card);
    });
  }

  function hydrateGalleryIframes() {
    if (state.gridHydrated) return;
    state.gridHydrated = true;
    const frames = dom.mockupsGrid.querySelectorAll("iframe[data-src]");
    frames.forEach((frame) => {
      if (!frame.getAttribute("src")) {
        frame.setAttribute("src", frame.dataset.src);
      }
    });
  }

  function updateGalleryThumbScales() {
    if (state.view !== "grid") return;
    const buttons = dom.mockupsGrid.querySelectorAll(".mockup-preview-btn");
    buttons.forEach((btn) => {
      const w = btn.clientWidth;
      if (w > 0) {
        const scale = w / DISPLAY_NATIVE_WIDTH;
        btn.style.setProperty("--thumb-scale", scale.toFixed(4));
      }
    });
  }

  function updateBezelScale() {
    if (state.view !== "device") return;

    if (state.scaleMode === "native") {
      dom.scaleShell.style.width = `${CHASSIS_NATIVE_WIDTH}px`;
      dom.scaleShell.style.height = `${CHASSIS_NATIVE_HEIGHT}px`;
      dom.chassis.style.transform = "scale(1)";
      dom.scaleReadout.textContent = "1280×720 IPS viewport (1:1 native pixel scale, 100%)";
      return;
    }

    const stageRect = dom.bezelStage.getBoundingClientRect();
    const isStackedPins = window.innerWidth <= 820;
    const horizontalPad = isStackedPins ? 24 : 52;
    const verticalPinAllowance = !isStackedPins && state.pinsVisible ? 96 : 20;
    const verticalChromeAllowance = 72 + verticalPinAllowance;

    const availW = Math.max(280, stageRect.width - horizontalPad);
    const viewportAvailH = Math.max(
      340,
      window.innerHeight - dom.tourBar.getBoundingClientRect().bottom - verticalChromeAllowance
    );

    let scale = Math.min(availW / CHASSIS_NATIVE_WIDTH, viewportAvailH / CHASSIS_NATIVE_HEIGHT);
    if (isStackedPins) {
      scale = availW / CHASSIS_NATIVE_WIDTH;
    }
    scale = Math.min(1, Math.max(0.22, scale));

    const scaledW = Math.round(CHASSIS_NATIVE_WIDTH * scale);
    const scaledH = Math.round(CHASSIS_NATIVE_HEIGHT * scale);

    dom.scaleShell.style.width = `${scaledW}px`;
    dom.scaleShell.style.height = `${scaledH}px`;
    dom.chassis.style.transform = `scale(${scale.toFixed(4)})`;

    const pct = Math.round(scale * 100);
    dom.scaleReadout.textContent = `1280×720 MIPI-DSI touch viewport (${pct}% studio fit)`;
  }

  function selectHardwarePin(pinId) {
    state.selectedPinId = pinId;
    const pinButtons = dom.pinsLayer.querySelectorAll(".hw-pin");
    pinButtons.forEach((btn) => {
      btn.setAttribute("aria-pressed", String(btn.dataset.pinId === pinId));
    });

    if (!pinId) {
      dom.pinSpotlight.hidden = true;
      return;
    }

    const pin = HARDWARE_PINS.find((p) => p.id === pinId);
    if (!pin) {
      dom.pinSpotlight.hidden = true;
      return;
    }

    const target = getScreenById(pin.targetScreen);
    dom.pinSpotlightTitle.textContent = pin.detailTitle;
    dom.pinSpotlightDesc.textContent = pin.detailBody;
    dom.pinJumpBtn.textContent = `Open ${target.tabLabel.toLowerCase()} screen`;
    dom.pinJumpBtn.hidden = state.activeScreenId === target.id;
    dom.pinJumpBtn.onclick = () => {
      setActiveScreen(target.id, { updateIframe: true });
    };
    dom.pinSpotlight.hidden = false;
  }

  function setActiveScreen(screenId, options = { updateIframe: true }) {
    const screen = getScreenById(screenId);
    state.activeScreenId = screen.id;

    const index = SCREENS.findIndex((s) => s.id === screen.id);
    const relativePath = `screens/${screen.file}`;

    // Update iframe only when initiated from outer studio controls
    if (options.updateIframe) {
      const currentAttr = dom.bezelIframe.getAttribute("src") || "";
      if (currentAttr !== relativePath) {
        dom.bezelIframe.setAttribute("src", relativePath);
      }
    }

    // Update standalone link & stage caption
    dom.standaloneLink.href = relativePath;
    dom.activeFileReadout.textContent = `Active mockup: mockups/${relativePath}`;

    // Update 6-tab switcher
    const tabs = dom.screenTabsContainer.querySelectorAll(".screen-tab");
    tabs.forEach((tab) => {
      const active = tab.dataset.screenId === screen.id;
      tab.setAttribute("aria-selected", String(active));
    });

    // Update stepper counter
    dom.tourCounter.textContent = `${index + 1} of ${SCREENS.length}`;

    // Update inspector copy, build ideas & chip rows
    dom.inspectorTitle.textContent = screen.title;
    dom.inspectorTryCopy.textContent = screen.tryPrompt;
    dom.inspectorIdeasCopy.textContent = screen.buildIdeas;

    dom.chipSpecList.innerHTML = "";
    screen.chips.forEach((chip) => {
      const li = document.createElement("li");
      li.className = "chip-spec-item";

      const name = document.createElement("span");
      name.className = "chip-spec-name";
      name.textContent = chip.name;

      const role = document.createElement("span");
      role.className = "chip-spec-role";
      name.textContent = chip.name;
      role.textContent = chip.role;

      li.appendChild(name);
      li.appendChild(role);
      dom.chipSpecList.appendChild(li);
    });

    // Highlight bezel pins exercised by the active screen
    const pinButtons = dom.pinsLayer.querySelectorAll(".hw-pin");
    pinButtons.forEach((btn) => {
      const matched = screen.pins.includes(btn.dataset.pinId);
      btn.dataset.screenMatch = String(matched);
    });

    // Refresh pin spotlight jump button visibility if a pin is selected
    if (state.selectedPinId) {
      selectHardwarePin(state.selectedPinId);
    }

    // Highlight current card in grid view
    const cards = dom.mockupsGrid.querySelectorAll(".mockup-card");
    cards.forEach((card) => {
      card.dataset.current = String(card.dataset.cardScreenId === screen.id);
    });

    // Sync URL hash cleanly without scrolling
    const targetHash = state.view === "grid" ? "#grid" : `#${screen.id}`;
    if (window.location.hash !== targetHash) {
      history.replaceState(null, "", targetHash);
    }
  }

  function setView(view) {
    state.view = view === "grid" ? "grid" : "device";

    dom.viewOptions.forEach((btn) => {
      btn.setAttribute("aria-selected", String(btn.dataset.viewOption === state.view));
    });

    const isDevice = state.view === "device";
    dom.deviceWorkspace.hidden = !isDevice;
    dom.galleryWorkspace.hidden = isDevice;
    dom.scaleControlGroup.hidden = !isDevice;
    dom.pinSwitch.hidden = !isDevice;

    if (isDevice) {
      updateBezelScale();
      history.replaceState(null, "", `#${state.activeScreenId}`);
    } else {
      hydrateGalleryIframes();
      updateGalleryThumbScales();
      requestAnimationFrame(updateGalleryThumbScales);
      history.replaceState(null, "", "#grid");
    }
  }

  function setScaleMode(mode) {
    state.scaleMode = mode === "native" ? "native" : "fit";
    dom.deviceWorkspace.dataset.scaleMode = state.scaleMode;
    dom.scaleOptions.forEach((btn) => {
      btn.setAttribute("aria-checked", String(btn.dataset.scaleOption === state.scaleMode));
    });
    updateBezelScale();
  }

  function setPinsVisible(visible) {
    state.pinsVisible = Boolean(visible);
    dom.pinSwitch.setAttribute("aria-checked", String(state.pinsVisible));
    dom.bezelPinFrame.dataset.pinsVisible = String(state.pinsVisible);
    if (!state.pinsVisible && state.selectedPinId) {
      selectHardwarePin(null);
    }
    updateBezelScale();
  }

  function stepScreen(delta) {
    const idx = SCREENS.findIndex((s) => s.id === state.activeScreenId);
    const nextIdx = (idx + delta + SCREENS.length) % SCREENS.length;
    if (state.view !== "device") {
      setView("device");
    }
    setActiveScreen(SCREENS[nextIdx].id, { updateIframe: true });
  }

  function bindEvents() {
    // View toggle: Interactive device view vs All 6 mockups grid
    dom.viewOptions.forEach((btn) => {
      btn.addEventListener("click", () => {
        setView(btn.dataset.viewOption);
      });
    });

    // Scale mode toggle: Fit stage vs 1:1 native 1280x720
    dom.scaleOptions.forEach((btn) => {
      btn.addEventListener("click", () => {
        setScaleMode(btn.dataset.scaleOption);
      });
    });

    // Hardware pins toggle switch
    dom.pinSwitch.addEventListener("click", () => {
      setPinsVisible(!state.pinsVisible);
    });

    // Prev / Next tour buttons + Left/Right keyboard navigation outside inputs
    dom.prevBtn.addEventListener("click", () => stepScreen(-1));
    dom.nextBtn.addEventListener("click", () => stepScreen(1));

    window.addEventListener("keydown", (event) => {
      if (event.altKey || event.ctrlKey || event.metaKey) return;
      const tag = document.activeElement ? document.activeElement.tagName : "";
      if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") return;
      if (event.key === "ArrowLeft") {
        stepScreen(-1);
      } else if (event.key === "ArrowRight") {
        stepScreen(1);
      }
    });

    // Listen for postMessage navigation sync from inside the active bezel iframe
    window.addEventListener("message", (event) => {
      if (!dom.bezelIframe || event.source !== dom.bezelIframe.contentWindow) {
        return;
      }
      const data = event.data;
      if (!data || data.type !== "tab5-screen" || typeof data.screen !== "string") {
        return;
      }
      const matched = getScreenByFilename(data.screen);
      if (matched && matched.id !== state.activeScreenId) {
        setActiveScreen(matched.id, { updateIframe: false });
      }
    });

    // Same-origin load fallback sync when navigating via relative <a href="..."> links inside bezel
    dom.bezelIframe.addEventListener("load", () => {
      try {
        const pathname = dom.bezelIframe.contentWindow.location.pathname;
        const matched = getScreenByFilename(pathname);
        if (matched && matched.id !== state.activeScreenId) {
          setActiveScreen(matched.id, { updateIframe: false });
        }
      } catch (_err) {
        // Ignore cross-origin access errors if opened via file://
      }
    });

    // Responsive ResizeObserver for smooth auto-scaling
    if ("ResizeObserver" in window) {
      const stageObserver = new ResizeObserver(() => {
        updateBezelScale();
      });
      stageObserver.observe(dom.bezelStage);

      const gridObserver = new ResizeObserver(() => {
        updateGalleryThumbScales();
      });
      gridObserver.observe(dom.mockupsGrid);
    }

    window.addEventListener("resize", () => {
      updateBezelScale();
      updateGalleryThumbScales();
    });
  }

  function applyInitialHash() {
    const raw = (window.location.hash || "").replace(/^#/, "").trim();
    if (raw === "grid") {
      setActiveScreen("home", { updateIframe: true });
      setView("grid");
      return;
    }
    const matched = SCREENS.find((s) => s.id === raw || s.file === raw);
    if (matched) {
      setActiveScreen(matched.id, { updateIframe: true });
    } else {
      setActiveScreen("home", { updateIframe: true });
    }
    setView("device");
  }

  function init() {
    cacheDom();
    buildScreenTabs();
    buildHardwarePins();
    buildGalleryGrid();
    bindEvents();
    applyInitialHash();
    updateBezelScale();
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", init);
  } else {
    init();
  }
})();
