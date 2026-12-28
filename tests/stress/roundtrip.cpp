/*
 * roundtrip.cpp - load/save/load helper for the stress harness
 *
 * Copyright (c) 2026 LMMS developers
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include <QCoreApplication>
#include <QDebug>
#include <QStringList>

#include "AudioEngine.h"
#include "AutomationClip.h"
#include "Engine.h"
#include "MidiClip.h"
#include "Note.h"
#include "PatternStore.h"
#include "Song.h"
#include "Track.h"
#include "TrackContainer.h"

// Compare loaded musical data. XML attribute order and generated IDs can change
// across saves even when the music is identical.
static QStringList musicalState(lmms::Song& song)
{
	using namespace lmms;
	QStringList state{QString("tempo %1").arg(song.getTempo())};
	const TrackContainer* containers[] = {&song, Engine::patternStore()};
	for (const auto* container : containers)
	{
		state << QString("tracks %1").arg(container->tracks().size());
		for (const auto* track : container->tracks())
		{
			state << QString("track %1 %2 %3 %4").arg(static_cast<int>(track->type()))
				.arg(track->isMuted()).arg(track->isSolo()).arg(track->name());
			for (const auto* clip : track->getClips())
			{
				state << QString("clip %1 %2 %3 %4").arg(clip->startPosition().getTicks())
					.arg(clip->length().getTicks()).arg(clip->startTimeOffset().getTicks()).arg(clip->isMuted());
				if (const auto* midi = dynamic_cast<const MidiClip*>(clip))
				{
					for (const auto* note : midi->notes())
					{
						state << QString("note %1 %2 %3 %4 %5").arg(note->pos().getTicks())
							.arg(note->length().getTicks()).arg(note->key())
							.arg(static_cast<int>(note->getVolume())).arg(static_cast<int>(note->getPanning()));
					}
				}
				else if (const auto* automation = dynamic_cast<const AutomationClip*>(clip))
				{
					state << QString("automation %1").arg(static_cast<int>(automation->progressionType()));
					const auto& nodes = automation->getTimeMap();
					for (auto it = nodes.cbegin(); it != nodes.cend(); ++it)
					{
						state << QString("point %1 %2 %3").arg(it.key())
							.arg(it->getInValue(), 0, 'g', 9).arg(it->getOutValue(), 0, 'g', 9);
					}
				}
			}
		}
	}
	return state;
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	if (argc < 4)
	{
		std::fprintf(stderr, "usage: %s <in.mmp> <out1.mmp> <out2.mmp> [loops]\n", argv[0]);
		return 2;
	}

	const int loops = argc > 4 ? std::max(1, std::atoi(argv[4])) : 1;
	lmms::Engine::init(true);
	lmms::Engine::audioEngine()->audioDev()->stopProcessing();
	auto* song = lmms::Engine::getSong();
	int result = 0;
	do
	{
		std::size_t trackCount = 0;
		for (int loop = 0; loop < loops; ++loop)
		{
			song->loadProject(QString::fromLocal8Bit(argv[1]));
			if (song->isEmpty())
			{
				result = 3;
				break;
			}
			trackCount = song->tracks().size();
			const auto before = musicalState(*song);
			if (!song->saveProjectFile(QString::fromLocal8Bit(argv[2])))
			{
				result = 4;
				break;
			}

			song->clearProject();
			song->loadProject(QString::fromLocal8Bit(argv[2]));
			const auto after = musicalState(*song);
			if (before != after)
			{
				const auto diff = std::mismatch(before.cbegin(), before.cend(), after.cbegin(), after.cend());
				const auto index = std::distance(before.cbegin(), diff.first);
				qWarning() << "Loop" << loop + 1 << "entry" << index
					<< "expected" << before.value(index, "<end>") << "got" << after.value(index, "<end>");
				result = 5;
				break;
			}
			if (!song->saveProjectFile(QString::fromLocal8Bit(argv[3])))
			{
				result = 6;
				break;
			}
		}
		if (result == 0) { std::printf("tracks=%zu loops=%d\n", trackCount, loops); }
	} while (false);

	lmms::Engine::destroy();
	return result;
}
