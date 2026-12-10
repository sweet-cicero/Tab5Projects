/* Donnie's PKE Meter & EVP Evidence Tablet - Showcase Studio & 4-Way Rotatable Bezel */

(function () {
  "use strict";

  const CHASSIS_NATIVE_WIDTH = 1352;
  const CHASSIS_NATIVE_HEIGHT = 784;
  const DISPLAY_LANDSCAPE_W = 1280;
  const DISPLAY_LANDSCAPE_H = 720;

  const ORIENT_LOCK_STORAGE_KEYS = [
    "tab5_orientation_locked",
    "tab5_orient_locked",
    "tab5-orient-locked",
    "tab5-orientation-lock"
  ];

  const ANGLE_LABELS = {
    0: "Landscape 0°",
    90: "Portrait 90°",
    180: "Inv. Landscape 180°",
    270: "Inv. Portrait 270°"
  };

  /**
   * All 6 interactive 1280x720 / 720x1280 Ghost-Hunting Field Rig screens (#51 & #60).
   */
  const SCREENS = [
    {
      id: "home",
      file: "home.html",
      tabLabel: "PKE hub",
      title: "PKE meter and spirit-box command hub",
      tryPrompt:
        "Sweep the 5-segment K-II LED bar, rotate between 1280×720 Landscape console and 720×1280 handheld Portrait PKE Tricorder, toggle Orientation Lock, or launch any field tool.",
      fieldMission:
        "Hold the tablet vertically in Portrait 90° like a handheld PKE Tricorder while patrolling dark hallways, watching the K-II LEDs climb toward Red Spike as the Spirit-Box logs mystery words.",
      hardwareSummary: "ESP32-P4 60 FPS 4-way engine, BMI270 auto-rotate, ES8388 Geiger/Spirit synth, RX8130CE",
      pins: ["dual-mcu", "headphone-spk", "grove-porta", "bmi270"],
      chips: [
        {
          name: "ESP32-P4 4-orientation 60 FPS framebuffer",
          role: "Zero-realloc dirty-tile engine rearranging live between 1280×720 Landscape and 720×1280 Portrait Tricorder"
        },
        {
          name: "BMI270 4-way gravity auto-rotate & lock",
          role: "350 ms hysteresis and flat-floor deadzone with one-tap Orientation Lock so floor traps never flip mid-watch"
        },
        {
          name: "ES8388 synth & RX8130CE evidence clock",
          role: "Drives accelerating Geiger clicks, FM Spirit-Box sweeps, and timestamped paranormal word logs"
        }
      ]
    },
    {
      id: "evp-lab",
      file: "evp-lab.html",
      tabLabel: "EVP lab",
      title: "EVP waterfall and reverse audio recorder",
      tryPrompt:
        "Watch the 60 FPS scrolling frequency waterfall and Left-vs-Right whisper compass, plug in 3.5 mm live headphone monitoring, record a 5-second EVP clip, and play it at 1x, 0.5x half-speed, or reversed.",
      fieldMission:
        "Ask a quiet question in a spooky room, watch whether the dual-mic compass points Left or Right when a whisper sounds, then replay your clip backward or at eerie half-speed through headphones.",
      hardwareSummary: "ES7210 dual-mic array (L/R balance + FFT), 3.5 mm EVP jack, ES8388, MicroSD WAV",
      pins: ["dual-mics", "headphone-spk", "microsd"],
      chips: [
        {
          name: "Everest ES7210 dual-microphone array (0x40)",
          role: "Front stereo mics pinpoint Left-vs-Right sound origin and feed the 60 FPS scrolling frequency waterfall"
        },
        {
          name: "3.5 mm EVP headphone jack & ES8388 audio",
          role: "Auto-detected headphone jack enables live boosted listening plus 1x, 8 kHz half-speed, and sample-reversed playback"
        },
        {
          name: "32 MB PSRAM & MicroSD WAV recorder",
          role: "Records 5-second 16 kHz PCM audio clips in memory and saves timestamped WAV files to MicroSD"
        }
      ]
    },
    {
      id: "seismo-box",
      file: "seismo-box.html",
      tabLabel: "Music box",
      title: "Paranormal music box and footstep seismograph",
      tryPrompt:
        "Tap Lock orientation before laying the Tab5 flat on the floor, pick Hair, Medium, or Heavy sensitivity, arm the 3-second countdown, and test a floor vibration to chime and auto-snap.",
      fieldMission:
        "Lock your preferred screen orientation, lay the tablet flat on a creaky staircase, and step back: the slightest 0.001g footstep plays the haunted music-box melody and snaps a trap photo.",
      hardwareSummary: "Bosch BMI270 ±2g micro-vibration seismograph + flat deadzone, 1W speaker, SC2356 auto-snap",
      pins: ["bmi270", "headphone-spk", "csi-camera"],
      chips: [
        {
          name: "Bosch BMI270 6-axis sensor at ±2g max gain",
          role: "High-pass micro-vibration filter plots 0.001g floor creaks on a 60 FPS wiper seismograph with flat-floor deadzone"
        },
        {
          name: "NS4150B 1W speaker & SC2356 trap trigger",
          role: "Plays the haunted music-box chime melody while capturing an automatic evidence frame on vibration breach"
        }
      ]
    },
    {
      id: "trap-camera",
      file: "trap-camera.html",
      tabLabel: "Trap cam",
      title: "63x night-boost motion trap and anomaly camera",
      tryPrompt:
        "Cycle through Phosphor + Motion Glow, Motion Delta X-Ray, Red Night Watch, Cold-Spot IR Overlay, and Raw Night Boost in upright Landscape or Portrait, or press Snap evidence.",
      fieldMission:
        "Prop the tablet upright in Landscape or Portrait facing a dark doorway with Arm Motion Trap on so still furniture stays dim while moving shadows glow neon green into the 4-slot evidence strip.",
      hardwareSummary: "SC2356 2MP MIPI-CSI camera (63x upright in all 4 rotations), MLX90640 IR overlay, MicroSD",
      pins: ["csi-camera", "microsd", "grove-porta"],
      chips: [
        {
          name: "SmartSens SC2356 2MP MIPI-CSI camera (0x36)",
          role: "Boosted up to 63x low-light gain with upright video mapping across all 4 orientations and glowing motion delta"
        },
        {
          name: "Grove MLX90640 32×24 thermal cold-spot fusion",
          role: "Blends live infrared cold-spot heatmap zones directly onto the night-vision camera viewfinder"
        },
        {
          name: "MicroSD 4-slot evidence capture strip",
          role: "Holds 4 instant PSRAM evidence thumbnails on screen and writes timestamped BMP photos to MicroSD"
        }
      ]
    },
    {
      id: "rf-drain",
      file: "rf-drain.html",
      tabLabel: "RF & drain",
      title: "2.4 GHz RF disturbance radar and battery drain watch",
      tryPrompt:
        "Tap Lock room RF baseline, switch between Internal 3D and External MMCX antennas, and monitor the polar RF shadow radar alongside live battery milliwatt surge and temperature drop curves.",
      fieldMission:
        "Lock the room's normal wireless baseline, then watch for sudden 2.4 GHz radio shadows, unexplained battery milliwatt drain spikes, or sudden chilly temperature drops.",
      hardwareSummary: "ESP32-C6 2.4 GHz RF baseline scope, 3D/MMCX antenna switch, INA226 mW drain, BMI270 temp",
      pins: ["dual-mcu", "usbc-power", "bmi270"],
      chips: [
        {
          name: "ESP32-C6-MINI-1U 2.4 GHz radio & MMCX switch",
          role: "Measures Wi-Fi and BLE multipath RSSI shifts against the locked baseline with internal/external antenna toggle"
        },
        {
          name: "TI INA226 power drain & BMI270 temp tracker",
          role: "Plots 60 FPS battery milliwatt and voltage drain surges alongside live onboard temperature drops"
        }
      ]
    },
    {
      id: "grove-upgrades",
      file: "grove-upgrades.html",
      tabLabel: "Port A",
      title: "Snap-in Grove Port A paranormal sensor upgrades",
      tryPrompt:
        "Switch across the three Port A modules (True K-II EMF Milligauss Meter, 32×24 Cold-Spot Thermal IR, and 4m Hallway Laser Tripwire), fire Bench Sim test spikes, or arm the laser doorway beam.",
      fieldMission:
        "Practice with Bench Sim spikes right out of the box or snap real M5Stack sensors into Port A to measure magnetic fields in milligauss, scan icy cold spots, and guard doorways with an invisible 4-meter laser beam.",
      hardwareSummary: "Grove Port A (GPIO 53/54 + 5V): BMM150 EMF, MLX90640/SHT40 Thermal, VL53L1X 4m Laser",
      pins: ["grove-porta", "csi-camera", "usba"],
      chips: [
        {
          name: "Grove Port A hot-plug I2C bus (GPIO 53/54 + 5V)",
          role: "1 Hz automatic hardware detection switching seamlessly between Bench Sim mode and live snap-in sensors"
        },
        {
          name: "BMM150 / MMC5603 3-axis K-II EMF magnetometer",
          role: "Measures Bx/By/Bz magnetic anomalies in milligauss and microtesla with Earth-field tare into the 5-LED bar"
        },
        {
          name: "MLX90640 thermal IR & VL53L1X 4m laser tripwire",
          role: "32×24 cold-spot heatmap imager plus 4000 mm invisible laser beam that triggers alarms and trap photos"
        }
      ]
    }
  ];

  /**
   * All 9 toggleable M5Stack Tab5 Ghost-Hunter hardware callout pins, with coordinates
   * for both horizontal Landscape rails (top/bottom) and vertical Portrait rails (left/right).
   */
  const HARDWARE_PINS = [
    {
      id: "dual-mics",
      label: "Dual ES7210 EVP mics",
      landscapeEdge: "top",
      landscapePos: 20,
      portraitEdge: "left",
      portraitPos: 18,
      detailTitle: "Dual ES7210 stereo EVP microphone array",
      detailBody:
        "Two front acoustic apertures wired to the Everest ES7210 stereo capture chip (0x40) for the 60 FPS frequency waterfall spectrogram and Left-vs-Right whisper origin compass.",
      targetScreen: "evp-lab"
    },
    {
      id: "csi-camera",
      label: "63x Night Trap cam",
      landscapeEdge: "top",
      landscapePos: 50,
      portraitEdge: "right",
      portraitPos: 14,
      detailTitle: "Front 2MP SC2356 63x low-light motion-trap camera",
      detailBody:
        "High-speed MIPI-CSI camera boosted up to 63x gain with upright demosaic mapping across all 4 device orientations, glowing motion-delta X-Ray, and Cold-Spot IR overlay.",
      targetScreen: "trap-camera"
    },
    {
      id: "dual-mcu",
      label: "ESP32-P4 + C6 RF radar",
      landscapeEdge: "top",
      landscapePos: 80,
      portraitEdge: "right",
      portraitPos: 32,
      detailTitle: "60 FPS ESP32-P4 engine + ESP32-C6 RF shadow radar",
      detailBody:
        "Dual-core processor driving bare-metal 60 FPS graphics in all 4 rotations while the ESP32-C6 tracks 2.4 GHz multipath RF disturbances across internal 3D or external MMCX antennas.",
      targetScreen: "rf-drain"
    },
    {
      id: "usbc-power",
      label: "INA226 drain & USB-C",
      landscapeEdge: "bottom",
      landscapePos: 9,
      portraitEdge: "left",
      portraitPos: 40,
      detailTitle: "INA226 battery-drain monitor & USB-C power",
      detailBody:
        "Tracks real-time milliwatt surges and voltage dips on the removable NP-F550 7.4V battery pack for paranormal battery-drain monitoring plus fast USB-C charging.",
      targetScreen: "rf-drain"
    },
    {
      id: "usba",
      label: "USB-A Host",
      landscapeEdge: "bottom",
      landscapePos: 24,
      portraitEdge: "left",
      portraitPos: 62,
      detailTitle: "USB-A 2.0 Host port (switched 5V rail)",
      detailBody:
        "Full-size USB Type-A port providing switched 5V power for external field lights, USB storage drives, or rugged accessories.",
      targetScreen: "grove-upgrades"
    },
    {
      id: "microsd",
      label: "MicroSD evidence",
      landscapeEdge: "bottom",
      landscapePos: 38,
      portraitEdge: "right",
      portraitPos: 50,
      detailTitle: "MicroSD evidence locker (WAV & BMP)",
      detailBody:
        "High-speed 4-bit MicroSD slot saving RX8130CE-timestamped EVP_YYYYMMDD_HHMMSS.WAV voice recordings and motion-trap BMP anomaly photos.",
      targetScreen: "trap-camera"
    },
    {
      id: "bmi270",
      label: "BMI270 seismograph",
      landscapeEdge: "bottom",
      landscapePos: 55,
      portraitEdge: "right",
      portraitPos: 68,
      detailTitle: "Bosch BMI270 4-way auto-rotate & ±2g seismograph",
      detailBody:
        "Drives automatic 4-orientation Landscape/Portrait layout switching (with flat-floor deadzone and Orientation Lock) plus 0.001g footstep seismograph triggers.",
      targetScreen: "seismo-box"
    },
    {
      id: "headphone-spk",
      label: "3.5mm EVP & speaker",
      landscapeEdge: "bottom",
      landscapePos: 74,
      portraitEdge: "right",
      portraitPos: 86,
      detailTitle: "3.5 mm live EVP headphone jack & 1W speaker",
      detailBody:
        "Hardware plug-detected 3.5 mm stereo jack for boosted live EVP headphone monitoring alongside the 1W speaker for Geiger clicks, Music Box chimes, and reverse EVP playback.",
      targetScreen: "evp-lab"
    },
    {
      id: "grove-porta",
      label: "Port A EMF/IR/Laser",
      landscapeEdge: "bottom",
      landscapePos: 92,
      portraitEdge: "left",
      portraitPos: 84,
      detailTitle: "Snap-in Grove Port A (EMF, Thermal IR & 4m Laser)",
      detailBody:
        "Hot-plug external I2C port (GPIO 53/54 + 5V) supporting BMM150/MMC5603 K-II EMF meters, MLX90640 32×24 Cold-Spot Thermal IR cameras, and VL53L1X 4m Laser Tripwires.",
      targetScreen: "grove-upgrades"
    }
  ];

  const state = {
    view: "device",             // "device" | "grid"
    scaleMode: "fit",           // "fit" | "native"
    pinsVisible: true,
    activeScreenId: "home",
    selectedPinId: null,
    gridHydrated: false,
    physicalAngle: 0,           // 0 | 90 | 180 | 270 (physical Tab5 tilt angle)
    uiAngle: 0,                 // 0 | 90 | 180 | 270 (active screen UI orientation; frozen when locked!)
    orientationLocked: false
  };

  const dom = {};

  function cacheDom() {
    dom.viewOptions = Array.from(document.querySelectorAll("[data-view-option]"));
    dom.scaleOptions = Array.from(document.querySelectorAll("[data-scale-option]"));
    dom.nativeScaleOption = document.getElementById("native-scale-option");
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
    dom.orientButtons = Array.from(document.querySelectorAll("[data-orient-angle]"));
    dom.orientLockSwitch = document.getElementById("orientation-lock-switch");
    dom.orientLockLabel = document.getElementById("orientation-lock-label");
    dom.lockShacklePath = document.getElementById("lock-shackle-path");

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

  function isPortraitAngle(angle) {
    return angle === 90 || angle === 270;
  }

  function readStoredLockState() {
    for (const store of [window.localStorage, window.sessionStorage]) {
      try {
        for (const key of ORIENT_LOCK_STORAGE_KEYS) {
          const val = store.getItem(key);
          if (val === "true" || val === "1" || val === "locked") return true;
          if (val === "false" || val === "0" || val === "auto") return false;
        }
      } catch (_e) {
        // Ignore storage permission issues
      }
    }
    return false;
  }

  function persistLockState(locked) {
    for (const store of [window.localStorage, window.sessionStorage]) {
      try {
        store.setItem("tab5_orient_locked", locked ? "true" : "false");
        store.setItem("tab5_orientation_locked", locked ? "true" : "false");
        store.setItem("tab5-orientation-lock", locked ? "locked" : "auto");
      } catch (_e) {
        // Ignore storage errors
      }
    }
  }

  function notifyIframeOrientationState() {
    if (!dom.bezelIframe || !dom.bezelIframe.contentWindow) return;
    const uiPortrait = isPortraitAngle(state.uiAngle);
    try {
      dom.bezelIframe.contentWindow.postMessage(
        {
          type: "tab5-set-orient-lock",
          locked: state.orientationLocked
        },
        "*"
      );
      dom.bezelIframe.contentWindow.postMessage(
        {
          type: "tab5-orientation",
          locked: state.orientationLocked,
          orientationLocked: state.orientationLocked,
          angle: state.uiAngle,
          physicalAngle: state.physicalAngle,
          orientation: uiPortrait ? "portrait" : "landscape"
        },
        "*"
      );
    } catch (_e) {
      // Ignore postMessage errors before load
    }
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

  function applyPinPositionsForOrientation() {
    const physicalPortrait = isPortraitAngle(state.physicalAngle);
    dom.bezelPinFrame.dataset.physicalOrient = physicalPortrait ? "portrait" : "landscape";

    const pinButtons = dom.pinsLayer.querySelectorAll(".hw-pin");
    pinButtons.forEach((btn) => {
      const pin = HARDWARE_PINS.find((p) => p.id === btn.dataset.pinId);
      if (!pin) return;
      const edge = physicalPortrait ? pin.portraitEdge : pin.landscapeEdge;
      const pos = physicalPortrait ? pin.portraitPos : pin.landscapePos;

      btn.className = `hw-pin hw-pin--${edge}`;
      if (edge === "top" || edge === "bottom") {
        btn.style.left = `${pos}%`;
        btn.style.top = "";
      } else {
        btn.style.top = `${pos}%`;
        btn.style.left = "";
      }
    });
  }

  function buildHardwarePins() {
    dom.pinsLayer.innerHTML = "";
    HARDWARE_PINS.forEach((pin) => {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = `hw-pin hw-pin--${pin.landscapeEdge}`;
      btn.style.left = `${pin.landscapePos}%`;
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
    applyPinPositionsForOrientation();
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
      desc.textContent = screen.fieldMission;

      const hw = document.createElement("p");
      hw.className = "mockup-card-hw";
      const hwStrong = document.createElement("strong");
      hwStrong.textContent = "Tab5 sensors: ";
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
        const scale = w / DISPLAY_LANDSCAPE_W;
        btn.style.setProperty("--thumb-scale", scale.toFixed(4));
      }
    });
  }

  /**
   * Computes exact 4-orientation physical chassis transform & inner iframe dimensions/rotation.
   */
  function updateBezelScale() {
    if (state.view !== "device") return;

    const physicalPortrait = isPortraitAngle(state.physicalAngle);
    const uiPortrait = isPortraitAngle(state.uiAngle);

    const boxW = physicalPortrait ? CHASSIS_NATIVE_HEIGHT : CHASSIS_NATIVE_WIDTH;
    const boxH = physicalPortrait ? CHASSIS_NATIVE_WIDTH : CHASSIS_NATIVE_HEIGHT;

    const uiW = uiPortrait ? DISPLAY_LANDSCAPE_H : DISPLAY_LANDSCAPE_W;
    const uiH = uiPortrait ? DISPLAY_LANDSCAPE_W : DISPLAY_LANDSCAPE_H;

    // Update 1:1 native toggle label to show active UI pixel dimensions
    dom.nativeScaleOption.textContent = `1:1 native ${uiW}×${uiH}`;

    // Resize & orient inner iframe relative to the physical 1280x720 panel cutout
    dom.bezelIframe.style.width = `${uiW}px`;
    dom.bezelIframe.style.height = `${uiH}px`;

    if (state.uiAngle === 0) {
      dom.bezelIframe.style.transform = "none";
    } else if (state.uiAngle === 90) {
      dom.bezelIframe.style.transform = "translateY(720px) rotate(-90deg)";
    } else if (state.uiAngle === 180) {
      dom.bezelIframe.style.transform = "translate(1280px, 720px) rotate(180deg)";
    } else if (state.uiAngle === 270) {
      dom.bezelIframe.style.transform = "translateX(1280px) rotate(90deg)";
    }

    let scale = 1;
    if (state.scaleMode !== "native") {
      const stageRect = dom.bezelStage.getBoundingClientRect();
      const isStackedPins = window.innerWidth <= 820;

      const horizontalPinAllowance = !isStackedPins && state.pinsVisible && physicalPortrait ? 380 : 0;
      const horizontalPad = (isStackedPins ? 24 : 52) + horizontalPinAllowance;
      const verticalPinAllowance =
        !isStackedPins && state.pinsVisible ? (physicalPortrait ? 20 : 92) : 16;
      const verticalChromeAllowance = 112 + verticalPinAllowance;

      const availW = Math.max(240, stageRect.width - horizontalPad);
      const viewportAvailH = Math.max(
        300,
        window.innerHeight - dom.tourBar.getBoundingClientRect().bottom - verticalChromeAllowance
      );

      scale = Math.min(availW / boxW, viewportAvailH / boxH);
      if (isStackedPins && !physicalPortrait) {
        scale = availW / boxW;
      }
      scale = Math.min(1, Math.max(0.22, scale));
    }

    const scaledW = Math.round(boxW * scale);
    const scaledH = Math.round(boxH * scale);

    dom.scaleShell.style.width = `${scaledW}px`;
    dom.scaleShell.style.height = `${scaledH}px`;

    const s = scale.toFixed(4);
    if (state.physicalAngle === 0) {
      dom.chassis.style.transform = `scale(${s})`;
    } else if (state.physicalAngle === 90) {
      dom.chassis.style.transform = `scale(${s}) translateX(784px) rotate(90deg)`;
    } else if (state.physicalAngle === 180) {
      dom.chassis.style.transform = `scale(${s}) translate(1352px, 784px) rotate(180deg)`;
    } else if (state.physicalAngle === 270) {
      dom.chassis.style.transform = `scale(${s}) translateY(1352px) rotate(270deg)`;
    }

    const pct = Math.round(scale * 100);
    const physLabel = ANGLE_LABELS[state.physicalAngle];
    if (state.orientationLocked && state.uiAngle !== state.physicalAngle) {
      dom.scaleReadout.textContent = `${uiW}×${uiH} screen locked at ${ANGLE_LABELS[state.uiAngle]} (physical tilt: ${physLabel}, ${pct}%)`;
    } else if (state.orientationLocked) {
      dom.scaleReadout.textContent = `${uiW}×${uiH} viewport locked at ${physLabel} (${pct}% field fit)`;
    } else {
      dom.scaleReadout.textContent = `${uiW}×${uiH} ${physLabel} auto-rotate (${pct}% field fit)`;
    }
  }

  function updateOrientationControlsUI() {
    dom.orientButtons.forEach((btn) => {
      const angle = Number(btn.dataset.orientAngle);
      btn.setAttribute("aria-checked", String(angle === state.physicalAngle));
    });

    dom.orientLockSwitch.setAttribute("aria-checked", String(state.orientationLocked));
    if (state.orientationLocked) {
      const lockedMode = isPortraitAngle(state.uiAngle) ? "Portrait" : "Landscape";
      dom.orientLockLabel.textContent = `Locked (${lockedMode})`;
      dom.lockShacklePath.setAttribute("d", "M5.4 7.2V5.1a2.6 2.6 0 0 1 5.2 0v2.1");
    } else {
      dom.orientLockLabel.textContent = "Auto-rotate";
      dom.lockShacklePath.setAttribute("d", "M5.4 7.2V5.1a2.6 2.6 0 0 1 5.0-1.0");
    }
  }

  function setPhysicalOrientation(angle) {
    const normalized = [0, 90, 180, 270].includes(angle) ? angle : 0;
    state.physicalAngle = normalized;
    if (!state.orientationLocked) {
      state.uiAngle = normalized;
    }
    applyPinPositionsForOrientation();
    updateOrientationControlsUI();
    updateBezelScale();
    notifyIframeOrientationState();
  }

  function setOrientationLocked(locked, options = { broadcast: true }) {
    state.orientationLocked = Boolean(locked);
    if (!state.orientationLocked) {
      // Immediately catch UI orientation up to current physical tilt when unlocked
      state.uiAngle = state.physicalAngle;
    }
    persistLockState(state.orientationLocked);
    updateOrientationControlsUI();
    updateBezelScale();
    if (options.broadcast) {
      notifyIframeOrientationState();
    }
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
    dom.pinJumpBtn.textContent = `Open ${target.tabLabel} tool`;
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

    if (options.updateIframe) {
      const currentAttr = dom.bezelIframe.getAttribute("src") || "";
      if (currentAttr !== relativePath) {
        dom.bezelIframe.setAttribute("src", relativePath);
      }
    }

    dom.standaloneLink.href = relativePath;
    dom.activeFileReadout.textContent = `Active tool: mockups/${relativePath}`;

    const tabs = dom.screenTabsContainer.querySelectorAll(".screen-tab");
    tabs.forEach((tab) => {
      const active = tab.dataset.screenId === screen.id;
      tab.setAttribute("aria-selected", String(active));
    });

    dom.tourCounter.textContent = `${index + 1} of ${SCREENS.length}`;

    dom.inspectorTitle.textContent = screen.title;
    dom.inspectorTryCopy.textContent = screen.tryPrompt;
    dom.inspectorIdeasCopy.textContent = screen.fieldMission;

    dom.chipSpecList.innerHTML = "";
    screen.chips.forEach((chip) => {
      const li = document.createElement("li");
      li.className = "chip-spec-item";

      const name = document.createElement("span");
      name.className = "chip-spec-name";
      name.textContent = chip.name;

      const role = document.createElement("span");
      role.className = "chip-spec-role";
      role.textContent = chip.role;

      li.appendChild(name);
      li.appendChild(role);
      dom.chipSpecList.appendChild(li);
    });

    const pinButtons = dom.pinsLayer.querySelectorAll(".hw-pin");
    pinButtons.forEach((btn) => {
      const matched = screen.pins.includes(btn.dataset.pinId);
      btn.dataset.screenMatch = String(matched);
    });

    if (state.selectedPinId) {
      selectHardwarePin(state.selectedPinId);
    }

    const cards = dom.mockupsGrid.querySelectorAll(".mockup-card");
    cards.forEach((card) => {
      card.dataset.current = String(card.dataset.cardScreenId === screen.id);
    });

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
    dom.viewOptions.forEach((btn) => {
      btn.addEventListener("click", () => {
        setView(btn.dataset.viewOption);
      });
    });

    dom.scaleOptions.forEach((btn) => {
      btn.addEventListener("click", () => {
        setScaleMode(btn.dataset.scaleOption);
      });
    });

    dom.pinSwitch.addEventListener("click", () => {
      setPinsVisible(!state.pinsVisible);
    });

    // 4-Way Physical Orientation controls
    dom.orientButtons.forEach((btn) => {
      btn.addEventListener("click", () => {
        setPhysicalOrientation(Number(btn.dataset.orientAngle));
      });
    });

    // Orientation Lock toggle switch
    dom.orientLockSwitch.addEventListener("click", () => {
      setOrientationLocked(!state.orientationLocked, { broadcast: true });
    });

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

    // Sync active screen & orientation lock state via postMessage from active bezel iframe
    window.addEventListener("message", (event) => {
      if (!dom.bezelIframe || event.source !== dom.bezelIframe.contentWindow) {
        return;
      }
      const data = event.data;
      if (!data || typeof data !== "object") return;

      if (data.type === "tab5-screen" && typeof data.screen === "string") {
        const matched = getScreenByFilename(data.screen);
        if (matched && matched.id !== state.activeScreenId) {
          setActiveScreen(matched.id, { updateIframe: false });
        }
        const incomingLocked =
          typeof data.orientLocked === "boolean"
            ? data.orientLocked
            : typeof data.locked === "boolean"
              ? data.locked
              : null;
        if (incomingLocked !== null && incomingLocked !== state.orientationLocked) {
          setOrientationLocked(incomingLocked, { broadcast: false });
        }
      } else if (
        data.type === "tab5-orientation-lock" ||
        data.type === "tab5-orient-lock" ||
        data.type === "tab5-lock" ||
        data.type === "tab5-orientation"
      ) {
        if (typeof data.locked === "boolean") {
          setOrientationLocked(data.locked, { broadcast: false });
        } else if (typeof data.orientationLocked === "boolean") {
          setOrientationLocked(data.orientationLocked, { broadcast: false });
        }
      }
    });

    // Storage event sync across same-origin frames
    window.addEventListener("storage", (event) => {
      if (event.key && ORIENT_LOCK_STORAGE_KEYS.includes(event.key)) {
        const nextLocked = readStoredLockState();
        if (nextLocked !== state.orientationLocked) {
          setOrientationLocked(nextLocked, { broadcast: false });
        }
      }
    });

    // Same-origin load fallback sync + initial lock broadcast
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
      notifyIframeOrientationState();
    });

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
    state.orientationLocked = readStoredLockState();
    buildScreenTabs();
    buildHardwarePins();
    buildGalleryGrid();
    updateOrientationControlsUI();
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
