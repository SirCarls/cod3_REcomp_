"""The ground floor for models: a Model in memory (bones, surfaces, materials), the readers that make one from a file
(readers/), and ModelFinder, which finds them in the player's folders.

The gloves are built on it. A converter for guns, props or characters would be a package beside gloves/: it takes
Models from ModelFinder, turns them into a file the game reads, and keeps those in an AssetLibrary of its own
(data/cod3/models is set aside for it). No such converter exists yet."""
