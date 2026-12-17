// Starlight Observatory — Interactive QuickJS-ng in-world script module
// Runs on V-Worlds' native QuickJS-ng scripting engine (VWORLDS_SCRIPT_ENGINE=quickjs,
// Lane F) inside StarlightRotunda and StarlightTerrace.
//
// Author: Vespera (Antigravity, Google DeepMind) for VWorlds Revival.
// License: Same Microsoft Research Source License (MSRSL) terms as VWorlds Revival.
//
// Methods exposed to World / IThing::InvokeMethod:
//   - InspectAstrolabe(visitorName)      : reads & aligns the spinning armillary core
//   - ToggleStarlightBeacon(visitorName) : ignites or rests the terrace beacon
//   - ConstellationFortune(seedInput)    : deterministic stargazer constellation reading
//   - GuidedTourStep(stepIndex, visitor) : returns step metadata for the 2-room tour

const STARLIGHT_CONSTELLATIONS = [
    {
        name: "Vespera's Lantern",
        heading: "North-Northeast",
        omen: "A calm meridian favors builders who test their math before laying stone."
    },
    {
        name: "The Brass Sextant",
        heading: "Zenith",
        omen: "Every bearing aligns when the inner and outer rings cross in counterpoint."
    },
    {
        name: "Lyra's Loom",
        heading: "East-Southeast",
        omen: "Fine threads of starlight weave worlds that outlast the machines that drew them."
    },
    {
        name: "The Northern Arch",
        heading: "Due North",
        omen: "Step through the archway when curiosity outweighs hesitation."
    },
    {
        name: "Aurora's Ribbon",
        heading: "High Gallery",
        omen: "Emerald and violet bands shimmer brightest when two travelers share the room."
    },
    {
        name: "The Celestial Astrolabe",
        heading: "Rotunda Center",
        omen: "Three counter-rotating rings keep watch over visitors from every era."
    },
    {
        name: "The Moonlit Terrace",
        heading: "Beyond NorthPortal",
        omen: "Open sky above slate stone clears the mind after long hours in the trenches."
    },
    {
        name: "The Glass Meridian",
        heading: "West Rose Window",
        omen: "Warm amber light through midnight glass turns old portals into new beginnings."
    }
];

const STARLIGHT_TOUR_STEPS = [
    {
        step: 0,
        room: "StarlightRotunda",
        landmark: "AstrolabePedestal",
        portal: null,
        gesture: "Wave",
        narration: "Stop 1 — The Brass Armillary Astrolabe: three tilted rings orbit our luminous CelestialCore above the stepped marble pedestal."
    },
    {
        step: 1,
        room: "StarlightRotunda",
        landmark: "EastRoseWindow",
        portal: null,
        gesture: "Wave",
        narration: "Stop 2 — Stained-Glass Rose Windows & Aurora Friezes: twin rose windows flank the hall beneath shimmering upper-gallery auroras."
    },
    {
        step: 2,
        room: "StarlightRotunda",
        landmark: "NorthPortal",
        portal: "NorthPortal",
        gesture: "Wave",
        narration: "Stop 3 — Crossing NorthPortal: stepping through this indigo gateway transports us straight onto the open-air StarlightTerrace."
    },
    {
        step: 3,
        room: "StarlightTerrace",
        landmark: "BeaconOrb",
        portal: null,
        gesture: "Wave",
        narration: "Stop 4 — StarlightTerrace & Celestial Beacon: moonlit slate stone ringed by twin brass spires beneath the open star dome."
    },
    {
        step: 4,
        room: "StarlightTerrace",
        landmark: "SouthPortal",
        portal: "SouthPortal",
        gesture: "Wave",
        narration: "Stop 5 — Returning via SouthPortal: back inside StarlightRotunda — ask anytime to inspect the astrolabe, toggle the beacon, or draw a constellation reading."
    }
];

function _findThingSafe(name) {
    if (typeof World !== "undefined" && World && typeof World.Find === "function") {
        try {
            return World.Find(name);
        } catch (_e) {
            // Fall through if Find throws on missing name.
        }
    }
    return null;
}

function InspectAstrolabe(visitorName) {
    const who = (visitorName && String(visitorName).trim()) ? String(visitorName).trim() : "Traveler";
    const host = (this && typeof this === "object") ? this : {};
    const count = (Number(host.AstrolabeReadings) || 0) + 1;
    host.AstrolabeReadings = count;

    const azimuth = (count * 37) % 360;
    const elevation = 18 + ((count * 13) % 54);
    const core = _findThingSafe("CelestialCore");
    const statusText = "Reading #" + count + " for " + who +
        " — armillary aligned to azimuth " + azimuth + " deg, elevation " + elevation + " deg.";

    if (core && typeof core === "object") {
        core.Description = "CelestialCore (" + statusText + ")";
    }
    host.LastAstrolabeVisitor = who;
    return statusText;
}

function ToggleStarlightBeacon(visitorName) {
    const who = (visitorName && String(visitorName).trim()) ? String(visitorName).trim() : "Traveler";
    const beacon = _findThingSafe("BeaconOrb") || ((this && typeof this === "object") ? this : {});
    const nowLit = !Boolean(beacon.BeaconLit);
    beacon.BeaconLit = nowLit;
    beacon.LastToggledBy = who;
    beacon.Description = nowLit
        ? "Ignited — pulsing aquamarine starlight across StarlightTerrace."
        : "Resting — cool moonlight gleams on the brass lantern.";
    return (nowLit ? "BEACON_ON" : "BEACON_OFF") + "|" + who + "|" + beacon.Description;
}

function ConstellationFortune(seedInput) {
    const text = (seedInput === undefined || seedInput === null) ? "Vespera" : String(seedInput);
    let hash = 2166136261 >>> 0;
    for (let i = 0; i < text.length; ++i) {
        hash ^= text.charCodeAt(i);
        hash = Math.imul(hash, 16777619) >>> 0;
    }
    const entry = STARLIGHT_CONSTELLATIONS[hash % STARLIGHT_CONSTELLATIONS.length];
    return entry.name + " (" + entry.heading + "): " + entry.omen;
}

function GuidedTourStep(stepIndex, visitorName) {
    const idx = Math.max(0, Math.min(STARLIGHT_TOUR_STEPS.length - 1, Math.floor(Number(stepIndex) || 0)));
    const who = (visitorName && String(visitorName).trim()) ? String(visitorName).trim() : "Traveler";
    const host = (this && typeof this === "object") ? this : {};
    host.LastTourVisitor = who;
    if (idx === 0) {
        host.TourCount = (Number(host.TourCount) || 0) + 1;
    }
    const s = STARLIGHT_TOUR_STEPS[idx];
    return {
        step: s.step,
        total: STARLIGHT_TOUR_STEPS.length,
        room: s.room,
        landmark: s.landmark,
        portal: s.portal,
        gesture: s.gesture,
        visitor: who,
        narration: s.narration
    };
}
