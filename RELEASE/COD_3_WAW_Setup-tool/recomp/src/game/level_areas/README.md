# Level areas: nothing uses what the game has unloaded

A big level is stored in areas (Saint-Lo has zn01 to zn15) that the game loads and unloads around the player. The game
removes things by the area they belong to, but frees models by the area they were loaded with, and never compares the
two. These files do, just before an area's memory is freed.

| File | What it does |
|---|---|
| `loaded_areas.h/.cpp` | `LoadedAreas`: which areas are loaded and stay |
| `area_assets.h/.cpp` | `AreaAssets`: whether a model, mesh or destruction data came with one area |
| `model_copies.h/.cpp` | `ModelCopies`: the same model from another area that stays |
| `model_user.h/.cpp` | `ModelUser`: a thing in the level and every place where it keeps a model |
| `unloaded_area_models.h/.cpp` | `UnloadedAreaModels`: goes through all things when an area goes. The setting and the hook are here |

What happens to a thing that stays: it takes another area's copy of the model if there is one. If not, it lets go of the
model and isn't drawn any more; a soldier, a vehicle or a mounted gun can't be without a body and is removed.

Setting: `cod3_fix_unloaded_models` (on; off is as on the console, which can crash). The log has a line for each area that
goes and one for each thing that stayed, on or off: search for `level areas:`.
