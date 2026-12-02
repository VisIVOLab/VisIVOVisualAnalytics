"""Sphinx configuration for VisIVO Visual Analytics docs.

Designed to build cleanly both locally (``make html`` in this directory) and
on Read the Docs (via ``.readthedocs.yaml`` in the repository root). All
content lives as Markdown next to this file; MyST parses ``.md`` into
Sphinx's document tree.
"""

from __future__ import annotations

import datetime
import os
import sys

# ── Project information ──────────────────────────────────────────────────────

# Site name: the docs now cover both the desktop tool (Visual Analytics)
# AND the CLI toolkit (Server), so the top-level project name is just
# "VisIVO". Each component identifies itself in its respective section /
# page titles.
project = "VisIVO"
author = "VisIVOLab"
copyright = f"{datetime.datetime.now().year}, {author}"
# Single-source the release string from the top-level CMakeLists.txt project()
# version when possible; fall back to "dev" if the file is unavailable.
release = "dev"
try:
    _cml = os.path.join(os.path.dirname(__file__), "..", "CMakeLists.txt")
    with open(_cml, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if line.lower().startswith("project("):
                # project(VisIVOVisualAnalytics VERSION 0.0.2 …)
                tokens = line.split()
                for i, tok in enumerate(tokens):
                    if tok.upper() == "VERSION" and i + 1 < len(tokens):
                        release = tokens[i + 1].rstrip(")")
                        break
                break
except OSError:
    pass

version = release  # short X.Y; same as full release here

# ── General configuration ────────────────────────────────────────────────────

extensions = [
    # Markdown via MyST. Most content in docs/ is `.md`; MyST lets Sphinx
    # ingest it without a conversion step.
    "myst_parser",
    # Generates :ref:`label` targets automatically from every section heading
    # so cross-document links Just Work.
    "sphinx.ext.autosectionlabel",
    # "Copy" button on code blocks.
    "sphinx_copybutton",
    # Grids / cards / dropdowns / tabs (modern docs UI primitives).
    "sphinx_design",
    # Old page addresses forward to the pages' new places (see `redirects`).
    "sphinx_reredirects",
]

# Treat both .rst and .md as source documents.
source_suffix = {
    ".rst": "restructuredtext",
    ".md": "markdown",
}

# MyST extensions used in the markdown sources.
myst_enable_extensions = [
    "colon_fence",      # ::: admonitions
    "deflist",          # term/definition lists
    "linkify",          # auto-link bare URLs
    "substitution",     # |variables|
    "tasklist",         # GitHub-style task lists
    "attrs_inline",     # inline attributes
    "fieldlist",        # field lists in markdown
]
myst_heading_anchors = 4   # generate slugs for h1..h4

# autosectionlabel: prefix labels with the document path so identical headings
# in different files don't collide. Cap at depth 2 so we don't generate labels
# for repeated sub-headings (e.g. "Status" / "Contract" appear under every
# service in service-mapping-note.md and would otherwise produce duplicate
# label warnings).
autosectionlabel_prefix_document = True
autosectionlabel_maxdepth = 2

templates_path = ["_templates"]

# Skip the sphinx scaffolding directory (left over from sphinx-quickstart),
# the build output, and the docs python project files / lock files which are
# not documentation content.
exclude_patterns = [
    ".venv",
    "build",
    "source",
    "_build",
    "Thumbs.db",
    ".DS_Store",
    "requirements.txt",
    "pyproject.toml",
    "uv.lock",
    "Makefile",
    ".gitignore",
    # Session-local scratch notes — git-ignored, never published. Excluded
    # here so Sphinx does not warn about a stray file when a developer has
    # one in their working tree.
    "context-chat.md",
]

# ── Redirects for moved pages ────────────────────────────────────────────────
# The documentation was split into user documentation (user/) and technical
# documentation (technical/) for 1.2.0 (issue #359). Every page that moved
# keeps its old address: sphinx-reredirects writes a small HTML page at the old
# path that forwards to the new one. Pages merged into one (the VR user guide
# pages into user/reference/vr) all forward to that page.
_moved_pages = {
    "architecture-note": "technical/architecture-note",
    "async-patterns": "technical/design/async-patterns",
    "backend-api": "technical/backend-api",
    "backend-api/assistant": "technical/backend-api/assistant",
    "backend-api/cosmology-analysis": "technical/backend-api/cosmology-analysis",
    "backend-api/cube": "technical/backend-api/cube",
    "backend-api/datasets": "technical/backend-api/datasets",
    "backend-api/dynspec": "technical/backend-api/dynspec",
    "backend-api/exports": "technical/backend-api/exports",
    "backend-api/headset-hub": "technical/backend-api/headset-hub",
    "backend-api/image": "technical/backend-api/image",
    "backend-api/isosurface": "technical/backend-api/isosurface",
    "backend-api/meta-files": "technical/backend-api/meta-files",
    "backend-api/node-soda": "technical/backend-api/node-soda",
    "backend-api/particle-render": "technical/backend-api/particle-render",
    "backend-api/polarisation": "technical/backend-api/polarisation",
    "backend-api/products": "technical/backend-api/products",
    "backend-api/regions": "technical/backend-api/regions",
    "backend-api/render": "technical/backend-api/render",
    "backend-api/reproducibility": "technical/backend-api/reproducibility",
    "backend-api/samp": "technical/backend-api/samp",
    "backend-api/sed-simulations": "technical/backend-api/sed-simulations",
    "backend-api/share": "technical/backend-api/share",
    "backend-api/sky-services": "technical/backend-api/sky-services",
    "backend-api/spectral": "technical/backend-api/spectral",
    "backend-api/tasks-finders": "technical/backend-api/tasks-finders",
    "backend-api/velocity": "technical/backend-api/velocity",
    "backend-api/volume-render": "technical/backend-api/volume-render",
    "backend-api/vr-launch": "technical/backend-api/vr-launch",
    "backend-api/vr-layers": "technical/backend-api/vr-layers",
    "backend-api/vr-pair": "technical/backend-api/vr-pair",
    "brick-pyramid": "technical/design/brick-pyramid",
    "catalogue3d-viewer": "technical/design/catalogue3d-viewer",
    "configuration": "technical/configuration",
    "copilot-backend": "technical/design/copilot-backend",
    "demo-datasets": "technical/demo-datasets",
    "deployment/hpc-slurm": "technical/deployment/hpc-slurm",
    "deployment/src-node": "technical/deployment/src-node",
    "deployment/vr-pairing": "technical/deployment/vr-pairing",
    "distributed-backend-design": "technical/design/distributed-backend-design",
    "kinematic-lasso": "technical/design/kinematic-lasso",
    "kinematic-model": "technical/design/kinematic-model",
    "large-cube-loading": "technical/design/large-cube-loading",
    "linked-views": "technical/design/linked-views",
    "movie-export": "technical/design/movie-export",
    "multi-user-backend": "technical/multi-user-backend",
    "path-profile": "technical/design/path-profile",
    "roadmap": "technical/roadmap",
    "server/visivo_filter": "technical/server/visivo_filter",
    "server/visivo_importer": "technical/server/visivo_importer",
    "server/visivo_server": "technical/server/visivo_server",
    "server/visivo_utils": "technical/server/visivo_utils",
    "server/visivo_viewer": "technical/server/visivo_viewer",
    "service-mapping-note": "technical/design/service-mapping-note",
    "testing": "technical/testing",
    "user-guide/catalogues-hips": "user/reference/catalogues-hips",
    "user-guide/copilot": "user/reference/copilot",
    "user-guide/copilot-self-hosted": "technical/deployment/copilot-self-hosted",
    "user-guide/cosmology": "user/reference/cosmology",
    "user-guide/cube-viewer": "user/reference/cube-viewer",
    "user-guide/getting-started": "user/reference/getting-started",
    "user-guide/glossary": "user/reference/glossary",
    "user-guide/image-viewer": "user/reference/image-viewer",
    "user-guide/interoperability": "user/reference/interoperability",
    "user-guide/kinematic-lasso": "user/reference/kinematic-lasso",
    "user-guide/moment-maps": "user/reference/moment-maps",
    "user-guide/pluto-output": "user/reference/pluto-output",
    "user-guide/polarimetry": "user/reference/polarimetry",
    "user-guide/publication-output": "user/reference/publication-output",
    "user-guide/raytraced-particles": "user/reference/raytraced-particles",
    "user-guide/raytraced-volumes": "user/reference/raytraced-volumes",
    "user-guide/region-pv-noise": "user/reference/region-pv-noise",
    "user-guide/sed-fitting": "user/reference/sed-fitting",
    "user-guide/simulations": "user/reference/simulations",
    "user-guide/skava-discovery": "user/reference/skava-discovery",
    "user-guide/source-finding": "user/reference/source-finding",
    "user-guide/spectral-tools": "user/reference/spectral-tools",
    "user-guide/troubleshooting": "user/reference/troubleshooting",
    "user-guide/vbt-viewer": "user/reference/vbt-viewer",
    "user-guide/velocity-fields": "user/reference/velocity-fields",
    "user-guide/vlkb-archive": "user/reference/vlkb-archive",
    "user-guide/vr-headset": "user/reference/vr",
    "user-guide/vr/analysis": "user/reference/vr",
    "user-guide/vr/cluster": "technical/deployment/vr-cluster",
    "user-guide/vr/controls": "user/reference/vr",
    "user-guide/vr/data-types": "user/reference/vr",
    "user-guide/vr/desktop": "user/reference/vr",
    "user-guide/vr/headset-app": "user/reference/vr",
    "user-guide/vr/index": "user/reference/vr",
    "user-guide/vr/public-loader": "technical/deployment/vr-public-loader",
    "user-guide/vr/quickstart": "user/reference/vr",
    "user-guide/vr/reference": "technical/vr/reference",
    "user-guide/vr/troubleshooting": "technical/vr/troubleshooting",
    "velocity-field-viewer": "technical/design/velocity-field-viewer",
}


def _relative_target(old: str, new: str) -> str:
    depth = old.count("/")
    return "../" * depth + new + ".html"


redirects = {old: _relative_target(old, new) for old, new in _moved_pages.items()}

# ── HTML output ──────────────────────────────────────────────────────────────

html_theme = "furo"
html_title = f"{project} {release}"
html_static_path = ["_static"]
html_show_sourcelink = False

# Furo customisation — light + dark palettes consistent with the desktop app's
# "deep blue + accent" theme. Two logo variants: dark wordmark on light theme,
# white wordmark on dark theme — both live in docs/_static/.
html_theme_options = {
    # When a logo is set, hide the redundant text title in the sidebar header.
    "sidebar_hide_name": True,
    "navigation_with_keys": True,
    # Light theme uses the brand-coloured wordmark (orange "i" dot + blue
    # orbit + dark-blue lettering) — same SVG shipped as the app icon at
    # icons/VisIVO.svg. Dark theme uses the all-white variant.
    "light_logo": "visivo_logo_light.svg",
    "dark_logo":  "visivo_logo_white.svg",
    "light_css_variables": {
        "color-brand-primary":  "#0b5fff",
        "color-brand-content":  "#0b5fff",
    },
    "dark_css_variables": {
        "color-brand-primary":  "#6aa6ff",
        "color-brand-content":  "#6aa6ff",
    },
    "footer_icons": [
        {
            "name": "GitHub",
            "url":  "https://github.com/VisIVOLab/VisIVOVisualAnalytics",
            "html": "",  # furo uses an svg icon by default
            "class": "fa-brands fa-github",
        },
        {
            # The lab that develops VisIVO, at INAF - Osservatorio Astrofisico
            # di Catania. A globe, drawn inline so no icon font is needed.
            "name": "VisIVOLab",
            "url":  "https://visivolab.oact.inaf.it",
            "html": (
                '<svg stroke="currentColor" fill="none" stroke-width="2" '
                'viewBox="0 0 24 24" width="1em" height="1em" aria-hidden="true">'
                '<circle cx="12" cy="12" r="10"></circle>'
                '<line x1="2" y1="12" x2="22" y2="12"></line>'
                '<path d="M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 '
                '15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"></path></svg>'
            ),
            "class": "",
        },
    ],
}

# Favicon shown in browser tabs (same logo, tiny scale). Use the coloured
# variant so it's recognisable on both light and dark browser chromes.
html_favicon = "_static/visivo_logo_light.svg"

# Disable Sphinx's noisy warning about Pygments lexers it can't infer from a
# fenced block language tag (most code blocks here are illustrative).
#
# `myst.xref_missing` is NOT suppressed: a `page#anchor` link without `.md`
# is written as a same-page anchor (`href="#page#anchor"`) and does not work,
# and this warning is the only thing that catches it. Write `page.md#anchor`.
suppress_warnings = [
    "misc.highlighting_failure",
]
