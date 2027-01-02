# NoAnnoy Game Tweaks

NoAnnoy is my own set of quality-of-life fixes, built for [PengVIn](https://radicle.network/nodes/oak.radicle.garden/rad%3Az2K8fticzSEZb5PF9YDFk2GHY3V3b). It isn't a port of another mod, though some parts build on other mods and expand them. I don't plan to port it to other forks, but anyone is welcome to.

[NoAnnoy](noannoy) has all the parts in one mod.

*Rockstar: if you're looking for a Director of Game Design, I'd consider it. You could use the help.*

**Everything is configurable**, but it comes preconfigured with my own recommended setup. Only the radio and headphone part is off, because it's experimental. Turn any feature on or off, and change highlight colours, range and more, in **Pause → PengVIn → Mods → NoAnnoy**.

![Two dropped guns outlined in red, bags of drugs in purple, cash in green and a necklace box in orange, on the road by a hot rod, with a light sweeping across them](noannoy/images/highlights.gif)

*Loot shows up without Focus, coloured by kind.*

![Jason on a bench next to a vending machine that is outlined in white, with a light sweeping across it](noannoy/images/sweep.gif)

*Doors and things you can use are white.*

![Focus switched on in the woods: Jason by a creek in a bright, full-colour scene, with white trails across the ground and the minimap at the bottom left](noannoy/images/screenshot.jpg)

*Focus with NoAnnoy: the screen gets brighter instead of darker.*

| Part | What it does |
| --- | --- |
| [Leonida Senses](leonida-senses) | Highlights loot, and Focus without slow motion or a time limit |
| [Seamless Radio](seamless-radio) | Experimental, off by default: music carries on between car and headphones |
| [Well Fed](well-fed) | Food buffs always on, no hunger |
| [Bret Buys It All](bret-buys-it-all) | Sell every animal to Bret by photo, at full price |
| [No Raid Cops](no-raid-cops) | No police in gang hideout raids |

## Install

In PengVIn's mod browser, add this under **Sources**, then install NoAnnoy and switch it on:

```
https://github.com/ShaneMain/NoAnnoy-Game-Tweaks
```

Or unpack a [release](https://github.com/ShaneMain/NoAnnoy-Game-Tweaks/releases) into `noannoy/` in your mods folder.

For title build 1.0.2.1, single player.

## Build

Needs Rust 1.88 or newer, a C++ compiler and the Vulkan headers (`vulkan-headers`, or `libvulkan-dev` on Debian and Ubuntu). In a mod's folder:

```
cargo build --release --locked
cargo test --release --locked
```

`./package.sh <folder>` makes the release archive. After a release, update `catalog.json`, which the mod browser reads. Release tags are `<folder>-v<version>`.

## Licence

[MIT](LICENSE). Bundled code is listed in each mod's `THIRD-PARTY.txt`.
