# ==============================================================================
# ui/styles.py — DataFrame & Component Styling Helpers
# ==============================================================================
# Provides the Styler factory for the event-log table.
# Color maps and row-styling logic are identical to the original mqtt_dash.py.
# ==============================================================================

import pandas as pd


# ── Status colour maps per theme (values must not be changed) ─────────────────

_LIGHT_COLORS: dict[str, tuple[str, str]] = {
    "CRITICAL":  ("#FFF1F2", "#E11D48"),
    "ACTIVE":    ("#F0FDF4", "#16A34A"),
    "CONNECTED": ("#F0FDFA", "#0D9488"),
    "OK":        ("#F8FAFC", "#64748B"),
}

_DARK_COLORS: dict[str, tuple[str, str]] = {
    "CRITICAL":  ("rgba(244,63,94,0.08)",  "#FB7185"),
    "ACTIVE":    ("rgba(16,185,129,0.06)", "#34D399"),
    "CONNECTED": ("rgba(20,184,166,0.06)", "#2FE4D0"),
    "OK":        ("rgba(148,163,184,0.05)", "#94A3B8"),
}


def style_log_dataframe(df: pd.DataFrame, theme_mode: str) -> pd.io.formats.style.Styler:
    """
    Return a Styler that colour-codes rows based on their Status value.

    Args:
        df:         The event-log DataFrame (already reversed for display).
        theme_mode: "Light Mode" or "Dark Mode" — selects the appropriate
                    colour palette.

    Returns:
        A pandas Styler with per-row background/text colours and a monospace
        font applied to all cells.
    """
    colors = _LIGHT_COLORS if theme_mode == "Light Mode" else _DARK_COLORS

    def row_style(row):
        status = row.get("Status", "")
        bg, text = colors.get(status, ("", ""))
        if bg:
            return [f"background-color: {bg}; color: {text}"] * len(row)
        return [""] * len(row)

    return (
        df.style
          .apply(row_style, axis=1)
          .set_properties(**{
              "font-family": "JetBrains Mono, monospace",
              "font-size": "0.8rem",
          })
    )
