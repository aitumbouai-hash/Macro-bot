# soggy Bot

soggy Bot is a macro bot for **Geometry Dash** made for showcases, testing and clean replays. It records your clicks together with the player's position, so playback stays closer to what you actually played. It runs on **Windows** and **Android 64-bit**.

This is a cheat mod. Use it for showcases and practice, not to fake progress.

## What it can do

**Macros**
- Record and play back your inputs, with coordinates (position, rotation and vertical speed at each click).
- Save and load macros from the in-game menu.
- Optional Auto Restart: playing a macro restarts the level for you.

**Importing and exporting**
- Import `.macro` (soggy Bot), `.gdr2` (for example Eclipse), `.gdr` (xdBot) and `.gdr.json` files.
- Export any macro as inputs in `.gdr2` and `.gdr.json`, so other bots can open it. Exports go to their own `exports` folder.
- Imported files only contain inputs, no coordinates, so accuracy can be lower than with a macro recorded here.

**Hacks**
- Input Fixes: puts the player back in the recorded position at each click.
- Speedhack with an adjustable speed, toggled from the clock button in the level.
- Noclip, with deaths and accuracy stats.
- Layout Mode.
- PathFinder (experimental): retries the level and backtracks from deaths to look for a route.
- Auto Macro is temporarily disabled because it was crashing the game.

**Safety and feedback**
- Auto Safe Mode (on by default): progress, stars and completions are not saved while the bot is recording, playing, or using noclip or speedhack.
- Cheat indicator: a small red dot in the corner while the bot is active.
- A semi-transparent "soggyBot" watermark while the bot is active, and a message on the level complete screen when a level was finished with a macro.
- Optional click sounds during playback.

**Look**
- Cat theme (a cat background) or the classic Geometry Dash style, chosen in the mod settings.

## How to use it

Open the pause menu and press the **B** button. From there you can record, play, save, load, import, export and switch the hacks on or off.

## About the code and AI

soggy Bot was built by gato_dasher with the help of AI assistants (Gemini and Claude). I decide what the mod does and test it in the game on PC and Android. Claude also organized the source code into folders by topic (core, formats, bot, pathfinder, hooks and ui), so it is easier to read and to keep working on with Claude.

## Credits

- **Developer:** gato_dasher
- **UI and design credits:** ploxli
