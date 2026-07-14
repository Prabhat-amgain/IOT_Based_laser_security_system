# ==============================================================================
# ui/theme.py — Dynamic CSS Theme Injection
# ==============================================================================
# Builds design-token dictionaries for Light Mode and Dark Mode and injects
# the full <style> block into the Streamlit page via st.markdown.
# Token values and CSS rules are identical to the original mqtt_dash.py.
# ==============================================================================

import streamlit as st


# ── Design token palettes (values must not be changed) ────────────────────────

_LIGHT_TOKENS = {
    "bg_deep":        "#F4F6F9",
    "panel":          "#FFFFFF",
    "panel_border":   "#E2E8F0",
    "text_primary":   "#1E293B",
    "text_muted":     "#64748B",
    "accent_red":     "#E11D48",
    "accent_green":   "#16A34A",
    "accent_neutral": "#0F172A",
    "sidebar_bg":     "#FFFFFF",
}

_DARK_TOKENS = {
    "bg_deep":        "#0F1115",
    "panel":          "#161920",
    "panel_border":   "#242936",
    "text_primary":   "#F1F5F9",
    "text_muted":     "#94A3B8",
    "accent_red":     "#F43F5E",
    "accent_green":   "#10B981",
    "accent_neutral": "#F8FAFC",
    "sidebar_bg":     "#0B0D10",
}


def inject_custom_css(theme_mode: str) -> None:
    """
    Inject a clean, professional card layout mapping tokens to light or dark variants.

    Args:
        theme_mode: Either "Light Mode" or "Dark Mode" (any other value defaults
                    to Dark Mode, matching the original behaviour).
    """
    tokens = _LIGHT_TOKENS if theme_mode == "Light Mode" else _DARK_TOKENS

    st.markdown(
        f"""
        <style>
        @import url('https://fonts.googleapis.com/css2?family=Inter:wght=400;500;600;700&family=JetBrains+Mono:wght=400;500&display=swap');

        /* ── Base Engine Core Structural Overrides ──────────────── */
        .stApp, .stApp > div, [data-testid="stAppViewContainer"], [data-testid="stMain"] {{
            background-color: {tokens['bg_deep']} !important;
            color: {tokens['text_primary']};
            font-family: 'Inter', sans-serif;
        }}
        [data-testid="stMainBlockContainer"], section.main > div {{
            background-color: {tokens['bg_deep']} !important;
        }}

        /* ── Typography & Headers ───────────────────────────────── */
        h1, h2, h3, h4, h5, h6 {{
            font-family: 'Inter', sans-serif !important;
            font-weight: 600 !important;
            color: {tokens['text_primary']} !important;
            letter-spacing: -0.3px;
        }}
        h1 {{
            font-weight: 700 !important;
            border-bottom: 1px solid {tokens['panel_border']};
            padding-bottom: 0.5rem;
        }}

        /* ── Clean Geometric Custom Cards ───────────────────────── */
        div[data-testid="stVerticalBlockBorderWrapper"] {{
            background-color: {tokens['panel']} !important;
            border: 1px solid {tokens['panel_border']} !important;
            border-radius: 8px !important;
            padding: 1.25rem !important;
            margin-bottom: 1rem;
            box-shadow: 0 1px 3px 0 rgba(0, 0, 0, 0.05) !important;
        }}

        /* ── Minimalist Sidebar Theme Override ──────────────────── */
        [data-testid="stSidebar"], [data-testid="stSidebar"] > div {{
            background-color: {tokens['sidebar_bg']} !important;
            border-right: 1px solid {tokens['panel_border']};
        }}
        [data-testid="stSidebar"] label, [data-testid="stSidebar"] p, [data-testid="stSidebar"] span {{
            color: {tokens['text_primary']} !important;
        }}

        /* ── Clean Minimal Metric Blocks ────────────────────────── */
        [data-testid="stMetric"] {{
            background-color: {tokens['bg_deep']} !important;
            border: 1px solid {tokens['panel_border']};
            border-radius: 6px;
            padding: 0.75rem 1rem !important;
        }}
        [data-testid="stMetricLabel"] {{
            color: {tokens['text_muted']} !important;
            font-size: 0.75rem !important;
            text-transform: uppercase;
            letter-spacing: 0.5px;
            font-weight: 500;
        }}
        [data-testid="stMetricValue"] {{
            font-family: 'JetBrains Mono', monospace !important;
            font-size: 1.5rem !important;
            color: {tokens['text_primary']} !important;
            font-weight: 600;
        }}

        /* ── UI Form Controls & Dropdowns ───────────────────────── */
        [data-testid="stSelectbox"] > div, [data-baseweb="select"], [data-baseweb="popover"] {{
            background-color: {tokens['panel']} !important;
            border-color: {tokens['panel_border']} !important;
            color: {tokens['text_primary']} !important;
        }}
        .stRadio label, .stCheckbox label, .stToggle label, .stSlider label {{
            color: {tokens['text_primary']} !important;
        }}

        /* ── Clean Uniform Buttons ──────────────────────────────── */
        .stButton button {{
            border-radius: 6px !important;
            font-family: 'Inter', sans-serif !important;
            font-weight: 500 !important;
            border: 1px solid {tokens['panel_border']} !important;
            background-color: {tokens['panel']} !important;
            color: {tokens['text_primary']} !important;
            padding: 0.4rem 1rem !important;
            transition: background-color 0.2s, border-color 0.2s;
        }}
        .stButton button:hover {{
            background-color: {tokens['bg_deep']} !important;
            border-color: {tokens['accent_red']} !important;
            color: {tokens['accent_red']} !important;
        }}

        /* ── Structural Layout Aesthetics ───────────────────────── */
        hr {{
            border: none !important;
            height: 1px !important;
            margin: 1.5rem 0 !important;
            background-color: {tokens['panel_border']} !important;
        }}
        [data-testid="stAlert"] {{
            border-radius: 6px !important;
            border: 1px solid {tokens['panel_border']} !important;
        }}
        [data-testid="stDataFrame"] {{
            border: 1px solid {tokens['panel_border']};
            border-radius: 6px;
        }}
        [data-testid="stCaptionContainer"], .stMarkdown p small {{
            color: {tokens['text_muted']} !important;
        }}
        .stMarkdown p, .stMarkdown li, .stMarkdown span {{
            color: {tokens['text_primary']};
        }}

        /* ── Minimalist Status Indicators ───────────────────────── */
        @keyframes pulse-indicator {{
            0%   {{ opacity: 0.4; }}
            50%  {{ opacity: 1.0; }}
            100% {{ opacity: 0.4; }}
        }}
        .armed-dot {{
            display: inline-block;
            width: 8px;
            height: 8px;
            border-radius: 50%;
            background-color: {tokens['accent_green']};
            margin-left: 8px;
            animation: pulse-indicator 2s infinite ease-in-out;
            vertical-align: middle;
        }}
        .breach-dot {{
            display: inline-block;
            width: 8px;
            height: 8px;
            border-radius: 50%;
            background-color: {tokens['accent_red']};
            margin-left: 8px;
            animation: pulse-indicator 0.8s infinite ease-in-out;
            vertical-align: middle;
        }}

        [data-testid="stModal"] {{
            background-color: {tokens['panel']} !important;
            border: 1px solid {tokens['panel_border']} !important;
        }}
        </style>
        """,
        unsafe_allow_html=True,
    )
