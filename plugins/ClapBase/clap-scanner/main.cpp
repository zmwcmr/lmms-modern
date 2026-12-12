/*
 * main.cpp - out-of-process CLAP bundle scanner
 *
 * Copyright (c) 2026 LMMS contributors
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
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#include <algorithm>
#include <cstdio>

#include <dlfcn.h>

#include <clap/clap.h>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace
{

QString utf8(const char* text)
{
	return text != nullptr ? QString::fromUtf8(text) : QString();
}

} // namespace

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	const auto arguments = application.arguments();
	if (arguments.size() != 4 || arguments.at(2) != QLatin1String("--output"))
	{
		std::fprintf(stderr,
			"usage: %s <bundle.clap> --output <result.json>\n", argv[0]);
		return 1;
	}

	const QString bundle = arguments.at(1);
	const QString output = arguments.at(3);
	QJsonArray entries;

	void* handle = dlopen(bundle.toUtf8().constData(), RTLD_NOW | RTLD_LOCAL);
	if (handle != nullptr)
	{
		auto* entry = static_cast<const clap_plugin_entry*>(
			dlsym(handle, "clap_entry"));
		if (entry != nullptr && entry->init != nullptr
			&& entry->get_factory != nullptr
			&& entry->init(bundle.toUtf8().constData()))
		{
			const auto* factory = static_cast<const clap_plugin_factory*>(
				entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
			if (factory != nullptr && factory->get_plugin_count != nullptr
				&& factory->get_plugin_descriptor != nullptr)
			{
				const uint32_t count = std::min<uint32_t>(
					factory->get_plugin_count(factory), 4096);
				for (uint32_t index = 0; index < count; ++index)
				{
					const auto* descriptor = factory->get_plugin_descriptor(
						factory, index);
					if (descriptor == nullptr) { continue; }

					bool isInstrument = false;
					bool isEffect = false;
					for (const char* const* feature = descriptor->features;
						feature != nullptr && *feature != nullptr; ++feature)
					{
						const QString value = utf8(*feature);
						isInstrument = isInstrument
							|| value == QLatin1String("instrument");
						isEffect = isEffect
							|| value == QLatin1String("audio-effect");
					}

					QJsonObject object;
					object.insert(QStringLiteral("format"),
						QStringLiteral("clap"));
					object.insert(QStringLiteral("path"), bundle);
					object.insert(QStringLiteral("classId"), utf8(descriptor->id));
					object.insert(QStringLiteral("uniqueId"), utf8(descriptor->id));
					object.insert(QStringLiteral("name"), utf8(descriptor->name));
					object.insert(QStringLiteral("vendor"), utf8(descriptor->vendor));
					object.insert(QStringLiteral("version"), utf8(descriptor->version));
					object.insert(QStringLiteral("isInstrument"), isInstrument);
					object.insert(QStringLiteral("isEffect"), isEffect);

					QJsonObject clazz;
					clazz.insert(QStringLiteral("id"), utf8(descriptor->id));
					clazz.insert(QStringLiteral("name"), utf8(descriptor->name));
					clazz.insert(QStringLiteral("isInstrument"), isInstrument);
					QJsonArray classes;
					classes.append(clazz);
					object.insert(QStringLiteral("classes"), classes);
					entries.append(object);
				}
			}
			if (entry->deinit != nullptr) { entry->deinit(); }
		}
		dlclose(handle);
	}

	QJsonObject root;
	root.insert(QStringLiteral("version"), 1);
	root.insert(QStringLiteral("format"), QStringLiteral("clap"));
	root.insert(QStringLiteral("entries"), entries);

	QFile file(output);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		std::fprintf(stderr, "could not write %s\n", output.toUtf8().constData());
		return 2;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	return file.error() == QFileDevice::NoError ? 0 : 3;
}
