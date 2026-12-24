"""Turns what other Call of Duty games look like into files Call of Duty 3 can use: camos (camos/), first-person arms
and gloves (gloves/), and the ground floor for other models (models/).

Each part only uses the ones before it:

    pictures/     reads pictures (.iwi, .dds, .tga, .png, .bmp, .gif) at their full size
    sources/      finds files in folders, in the games' archives and in Black Ops III mods
    models/       reads models into one shared form
    camos/        makes the game's camo files
    gloves/       makes the game's arms files

Everything is read from the player's own files when they ask for it. Nothing from any game is kept in this project.
The guide is docs/CONVERTERS.md; the files' layouts are in docs/formats/camos_and_arms.md."""
