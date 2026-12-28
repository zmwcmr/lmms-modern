<div align="center">
	<h1>
	<img src="https://raw.githubusercontent.com/LMMS/artwork/master/Icon%20%26%20Mimetypes/lmms-64x64.svg" alt="LMMS Logo"><br>LMMS
	</h1>
	<p>Cross-platform music production software</p>
	<p>
		<a href="https://lmms.io/">Website</a>
		⦁︎
		<a href="https://github.com/LMMS/lmms/releases">Releases</a>
		⦁︎
		<a href="https://lmms.io/documentation">User manual</a>
		⦁︎
		<a href="https://lmms.io/showcase/">Showcase</a>
		⦁︎
		<a href="https://lmms.io/lsp/">Sharing platform</a>
		⦁︎
		<a href="https://github.com/LMMS/lmms/wiki">Developer wiki</a>
		⦁︎
		<a href="https://lmms.github.io/lmms">Internal documentation</a>
	</p>
	<p>
		<a href="https://github.com/LMMS/lmms/actions/workflows/build.yml"><img src="https://github.com/LMMS/lmms/actions/workflows/build.yml/badge.svg" alt="Build status"></a>
		<a href="https://lmms.io/download"><img src="https://img.shields.io/github/release/LMMS/lmms.svg?maxAge=3600" 	alt="Latest stable release"></a>
		<a href="https://github.com/LMMS/lmms/releases"><img src="https://img.shields.io/github/downloads/LMMS/lmms/total.svg?maxAge=3600" alt="Overall downloads on Github"></a>
		<a href="https://discord.gg/3sc5su7"><img src="https://img.shields.io/badge/chat-on%20discord-7289DA.svg" alt="Join the chat at Discord"></a>
		<a href="https://explore.transifex.com/lmms/lmms"><img src="https://img.shields.io/badge/localise-on_transifex-green.svg"></a>
	</p>
</div>

LMMS Modern
-----------

This is the `zmwcmr/lmms-modern` fork. The website, releases, manual and badges above refer to upstream LMMS.
For this fork, start with the [documentation index](doc/README.md), [project roadmap](doc/roadmap.md)
and [DAW workflow comparison](doc/daw-benchmarks.md) (Chinese).

What is LMMS?
--------------

LMMS is an open-source cross-platform digital audio workstation designed for music production. It includes an advanced Piano Roll, Beat Sequencer, Song Editor, and Mixer for composing, arranging, and mixing music. The fork extends plugin hosting, the Qt interface and stability testing.

Features
---------

* Song-Editor for arranging melodies, samples, patterns, and automation
* Pattern-Editor for creating beats and patterns
* An easy-to-use Piano-Roll for editing patterns and melodies
* A Mixer with unlimited mixer channels and arbitrary number of effects
* Many powerful instrument and effect-plugins out of the box
* Full user-defined track-based automation and computer-controlled automation sources
* SoundFont2, LADSPA and GUS patches
* VST2, VST3, LV2 and CLAP instruments and effects, subject to platform and build options.
  See [plugin compatibility](doc/plugin-hosting/COMPATIBILITY.md) for isolation, editor and routing limits.
* MIDI file importing and exporting

Building
---------

See [building this fork](INSTALL.txt) for Qt 6, CMake options and local builds, then
[testing](tests/README) for headless and X11 checks. Upstream maintains the
[platform dependency lists](https://github.com/LMMS/lmms/wiki/Compiling).

Join LMMS-development
----------------------

The fork tracks integration work on `develop`. See [plugin hosting](doc/plugin-hosting/README.md)
and [UI tasks](doc/ui-ux.md). The contribution links below are for upstream LMMS.

If you are interested in LMMS, its programming, artwork, testing, writing demo songs, (and improving this README...) or something like that, you're welcome to participate in the development of LMMS!

Information about what you can do and how can be found in the [wiki](https://github.com/LMMS/lmms/wiki).

Before coding a new big feature, please _always_ [file an issue](https://github.com/LMMS/lmms/issues/new) for your idea and suggestions about your feature and about the intended implementation on GitHub, or ask in one of the tech channels on Discord and wait for replies! Maybe there are different ideas, improvements, or hints, or maybe your feature is not welcome/needed at the moment.
