# Firmware build and Git hygiene

CubeIDE project files (.project, .cproject, .ioc, linker script), source and vendor libraries remain tracked. Debug/ and Release/ are generated locally and ignored, including makefiles, object lists, ELF, MAP, dependency and stack-usage files. Do not add them with git add -f.

Independent build: scripts/check_firmware_build.py uses scripts/firmware_sources.txt (explicit source order initially preserved from the verified CubeIDE build). Add new application source files to this manifest when adding them to the IDE project; the checker rejects missing application files or duplicate/missing manifest entries. Review selected vendor driver entries if CubeMX changes enabled peripherals. Debug defaults to -Og/no LTO; Release remains -Os/no LTO. Independent checker --opt O0/Og/O1/O2/Os selects C optimization; default Og. CI native tests also compile -Og. CI uses the manifest, so no generated build files or CubeIDE installation are needed. No artifacts uploaded.

After pulling the cleanup commit, refresh the project in CubeIDE (F5), clean and rebuild to recreate Debug. If Git blocks the one-time pull because of changes in tracked Debug output, inspect git status --short and git diff -- Debug; save anything needed outside the repository first, then git restore --worktree -- Debug (only generated output), and git pull --ff-only. Do not discard source changes. If previously staged Debug output exists, inspect it before unstaging/restoring. Git history retains prior products; no history rewriting.

Owner-confirmed migration (2026-12-12): successfully pulled cleanup revision, built in CubeIDE, flashed, initial operation OK. No exact local size or post-build Git status reported. Use git status --short after build to verify no generated files appear.

Optimization comparison and selected build: runs 48999542957 and 48999689754; see SESSION_STATE. Pull, refresh CubeIDE, clean build, confirm -Og in compile console and perform bench regression. No source timing changes authorized in build-only increment.

Local optimized programming smoke test passed (2026-12-12): CubeProgrammer reported 39.59 KB and successful verification, consistent with CI -Og size. Initial 'Error finishing flash operation' resolved following basic connection/power/rebuild troubleshooting; root cause unconfirmed. See SESSION_STATE for diagnostic details. No runtime regression claimed.
