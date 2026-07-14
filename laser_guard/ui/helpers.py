# ==============================================================================
# ui/helpers.py — UI Utility Helpers
# ==============================================================================
# Small helper functions that produce browser-side side-effects via Streamlit
# components.  Implementation is identical to the original mqtt_dash.py.
# ==============================================================================

import streamlit as st


def play_hardware_sound() -> None:
    """
    Inject a repeating (4 pulses) sawtooth alert beep via the Web Audio API.

    Uses st.components.v1.html so the JavaScript executes in an invisible
    zero-height iframe.  The audio runs entirely client-side; no server round-
    trip is needed after the initial page load.
    """
    st.components.v1.html(
        """
        <script>
        try {
            var ctx = new (window.AudioContext || window.webkitAudioContext)();
            var now = ctx.currentTime;

            var totalBeeps = 4;       // Number of times the beep repeats
            var pulseDuration = 0.25; // Length of each beep (250ms)
            var pulseSpacing = 0.45;  // Time interval between the start of each beep (450ms)

            for (var i = 0; i < totalBeeps; i++) {
                var osc = ctx.createOscillator();
                var amp = ctx.createGain();

                var startTime = now + (i * pulseSpacing);
                var stopTime = startTime + pulseDuration;

                osc.type = 'sawtooth';
                osc.frequency.setValueAtTime(880, startTime); // 880Hz tone

                // Set volume and apply a slight exponential decay to prevent speaker clipping click artifacts
                amp.gain.setValueAtTime(0.4, startTime);
                amp.gain.exponentialRampToValueAtTime(0.01, stopTime);

                osc.connect(amp);
                amp.connect(ctx.destination);

                // Schedule the exact hardware execution times
                osc.start(startTime);
                osc.stop(stopTime);
            }
        } catch(e) { console.log('Audio blocked or unsupported', e); }
        </script>
        """,
        height=0,
        width=0,
    )
