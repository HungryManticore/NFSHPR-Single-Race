# Single Race mode for NFS Hot Pursuit Remastered
A mod that adds customizable Single Race mode to the game, replacing the Wall menu.

# A long rant about how we got here
Ever since the original NFS Hot Pursuit was released in 2010, I always wondered why the developers never implemented customizable single player races. Up until then, that feature had been present in all Need for Speed games and most racing games to date. I always felt that this severely decreased the replay value of the game - because each time I fired up an event, it looked exactly the same. I was also frustrated that in order to take my favourite car for a spin, I would have to browse through the extensive event list, to find the one that 1) mercifully lets me use the car that I want, and 2) more or less has the settings that I fancied playing at the moment (mode, weather, time of day etc.)

As someone who was never interested in multiplayer, I discarded the game pretty quickly. I would instead go back to play the original six Need for Speed games (TNFS - NFSHP2), because there I could freely set up races to my liking, instead of having to work with whatever the developers thought was "cool" at that time.

When Hot Pursuit Remastered came about, I was hoping that Stellar Entertainment would add a proper Single Race mode, but of course, that did not happen.

Then I started experimenting with Claude, working on smaller mods for other games. This eventually led me to make the [Event Randomizer mod](https://github.com/HungryManticore/NFSHPR-EventRandomizer), which randomizes the opponents, time of day, and weather in the Career mode. Once I got that working correctly, I thought I would try my luck and see if implementing fully customizable single races into the game was possible.

This mod is the result of that 16-year-old frustration, and also proof that the game engine handles custom races just fine (except a minor cop spawning bug - see the **Known issues** section below). Which makes me think that Criterion/Stellar could have done it easily themselves; they chose not to.

# What you get
- 100+ tracks to choose from; both Career and Multiplayer routes are used. Tracks are based on the vanilla game routes - Race, Duel, Hot Pursuit, Gauntlet, Preview, Rapid Response, and Time Trials.
- You can play each track either as a Race, a racer Hot Pursuit, or a cop Hot Pursuit.
- You can choose time of day, weather (Dry, Wet, Rain, Storm, Storm + Rain), and difficulty level (Easy/Medium/Hard). Storm is thunder and lightning on wet roads without rain; Storm + Rain adds the rain.
- Rain falls everywhere on the map when you pick Rain or Storm + Rain. The vanilla game only has rain in some parts of the map, so most routes stayed dry under a rainy sky. It stops under roofs and in tunnels. Set `RainEverywhere=0` under `[Conditions]` in `NFSHPR_SingleRace.ini` to keep only the game's own rain areas.
- Every setting of each difficulty level can be edited in `NFSHPR_SingleRace.ini`, in the `[Difficulty.<Race|HotPursuit|CopHotPursuit>.<Easy|Medium|Hard>]` and `[Difficulty.Weapons.<level>]` sections (added on the first start with the defaults): AI pace and speed, shortcut use, cop behaviour, car toughness, cop respawn time and AI weapon timing. The racer Hot Pursuit cops' defaults are tuned so they close in and ram instead of pacing alongside you; an ini that still has the old cop values is updated once. On Hard, wrecked cops come back after 45 s (it was 90 s, which left Hard with fewer cops than Medium after a couple of takedowns); an ini that still has the old 90 is updated once. The file is re-read at every Single Race launch. In racer Hot Pursuit, Hard uses Medium's AI racer pace, so the race leader no longer pulls away out of reach.
- You can turn time progression on or off: with it off, the clock stays at the time of day you picked for the whole event.
- You can set the traffic density: Event default (the event's own traffic) or levels 0-5, where 0 is no traffic, 1 is normal traffic and 5 is five times as much. It can also be set in `NFSHPR_SingleRace.ini` under `[Traffic] Density` (a percentage, 0-500; empty = the event's own).
- You can pick the number of AI opponents: 1-7 in Race and cop Hot Pursuit. The racer Hot Pursuit events are limited to 7 bots total due to engine limitations, but you can freely choose between 1-6 racers and 1-6 cops as long as the total number does not exceed 7.
- You can select any car from any class; the AI racers and cops will be randomized, based on the class of your vehicle.
- Or pick the grid yourself: set **Grid** to Custom in Race Settings, then choose the car and the colour or premade wrap of every AI racer and cop in the **Grid** tab. Cars of any class can be mixed; a field left on Random gets a random car of your class. The choices are saved in `NFSHPR_SingleRace.ini` under `[CustomRacers]` and `[CustomCops]`.
- You can customize your weapons. Two options are available: Custom, where you can choose whatever you want, and Classic Hot Pursuit inspired by NFS3, NFS High Stakes and NFS Hot Pursuit 2 where racers get no weapons, and cops get to use Helicopter, Roadblock, and Spike Strips.
- Cops no longer get stuck in walls in racer Hot Pursuit. Before a wrecked cop respawns, its spot is checked against the map's collision; a blocked spot is moved up to 3 m sideways, or the respawn waits until a clear spot comes up (at most 20 s). A cop that ends up inside a wall or off the road edge anyway (for example after the game's off-screen AI moved it) is put back on a clear spot after 3 seconds. A cop that the game keeps moving back and forth between two far-off spots is put back on the race line behind you. Both can be turned off in `NFSHPR_SingleRace.ini` under `[HotPursuit]`: `SafeCopRespawn`, `SafeCopRespawnMaxWait` (seconds) and `StuckCopWatchdog`.
- Parked cops in racer Hot Pursuit: with **Parked cops** in Race Settings (0 up to the number of cops), that many cops wait at spots along the route and join the chase when you come near, as in the Career events. The rest start behind the racers. The spots come from `scripts\routes\route<n>_cops.csv` and the race lines from `scripts\routes\route<n>_est.csv`; while you race, the helper also learns each route's line into `scripts\routes\route<n>.csv`.
- Wrecked cops come back behind you on the race line (150-350 m back, facing the race) instead of ahead of the leader, so they no longer turn up head-on or have to make a U-turn. Set `CopRespawnPosition=Ahead` under `[HotPursuit]` in `NFSHPR_SingleRace.ini` for the game's own spot.
- The Single Race event picker, as well as the race loading screen correctly display current Single Race settings.
- The Career mode remains untouched.

# Installation
Download the latest [release](../../releases). Unpack everything to the game's root directory.

# How to use
- Upon starting the game, you'll notice that the Wall menu has been replaced with Single Race.
- When you enter it, the game displays all Single Race tracks for you to choose, similar how the Career mode presents them.
- Press Start on your controller (or the key shown next to **Race Settings** at the bottom of the screen; F5 also works) to bring up the race setup menu.
- You can switch between the Race Setup, Weapons and Grid tabs by highlighting them and pressing the arrow keys or left or right on your D-pad. You can also switch between them using LB/RB on your controller. Hit A / Enter to confirm your selection.
- In the Grid tab (with Grid set to Custom), move between the fields with the D-pad or arrow keys. X / Space opens the list of a field, A / Enter takes the highlighted entry and B / Esc closes the list.
- Pick an event from the map and accept it. You will then proceed to the car selection screen. Accept your car to start the race.

# Screenshots
<img width="1920" height="1080" alt="Screenshot (98)" src="https://github.com/user-attachments/assets/f5289560-14b0-4d9e-bb1a-64ae2070d86b" />
<img width="1920" height="1080" alt="Screenshot (74)" src="https://github.com/user-attachments/assets/66cb99b6-eded-4ffb-883d-ebc8d19843c7" />
<img width="1920" height="1080" alt="Screenshot (75)" src="https://github.com/user-attachments/assets/e064f84b-5db0-42a0-adfd-7128def5921e" />
<img width="1920" height="1080" alt="Screenshot (84)" src="https://github.com/user-attachments/assets/993b1987-2c1f-491a-b15e-e0cf36b4fb50" />
<img width="1920" height="1080" alt="Screenshot (83)" src="https://github.com/user-attachments/assets/007f3280-ebe0-40db-8ddb-d0a2f65ca6d2" />


# Known issues and limitations
- **Rain in parts of the map** was an issue in the vanilla game as well: rain only fell in some zones even when selected. This is now fixed (see above).
- **Respawned cops could appear in incorrect locations**, such as on top of guard rails or inside tunnel walls, because the vanilla game never checks their spawn points. This is now fixed (see above); if a spot still looks wrong, the helper's log (`NFSHPR_SingleRace.log`, lines starting with `cops:`) shows what was checked.
- **Unknown compatibility with the [Event Randomizer mod](https://github.com/HungryManticore/NFSHPR-EventRandomizer).** They will likely conflict with one another, so it's best to avoid using both at the same time.
- **Multiplayer has not been tested**. In theory, the mod should not touch the online mode.

# Special thanks
ThirteenAG for the [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases)

The helper includes the decompression part of [zlib](https://zlib.net) 1.3.1 by Jean-loup Gailly and Mark Adler (zlib license, `src/zlib/LICENSE`) to read the map's collision data.

# AI disclosure
This project was made with Claude; I tested it myself.
