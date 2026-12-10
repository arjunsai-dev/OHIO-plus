# Editing the OHIO project report

Upload the source ZIP to Overleaf as a new project, select main.tex as the main document, and use pdfLaTeX. On a local TeX Live installation, run latexmk -pdf main.tex from this directory. The manuscript uses a two-page, two-column layout.

The prose, references, captions and both tables are editable in main.tex. The diagrams are vector PDFs and ship ready to include. To edit their design or regenerate the plots, change figures/draw.py or figures/latency.csv, install the Python package reportlab, and run:

    python3 figures/draw.py

Figure 2 uses the 360 rows in `figures/latency.csv` (three physical placements × ten variants × twelve message sizes). Table I in `main.tex` uses five of those sizes. Table II uses separate transpose measurements. Both tables are maintained directly in the TeX source.
