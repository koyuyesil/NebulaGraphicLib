#include "AppSettings.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
namespace NebulaApp
{
	namespace
	{
	std::string ReadTextFile(const std::filesystem::path& file)
	{
		std::ifstream stream(file);
		if (!stream)
		{
			return {};
		}
		std::ostringstream buffer;
		buffer << stream.rdbuf();
		return buffer.str();
	}

	std::string ExtractJsonValue(const std::string& json, const std::string& key)
	{
		const std::string token = "\"" + key + "\"";
		const size_t keyPos = json.find(token);
		if (keyPos == std::string::npos) return {};
		const size_t colonPos = json.find(':', keyPos + token.size());
		if (colonPos == std::string::npos) return {};
		size_t start = colonPos + 1;
		while (start < json.size() && std::isspace(static_cast<unsigned char>(json[start]))) ++start;
		if (start >= json.size()) return {};

		if (json[start] == '"')
		{
			const size_t end = json.find('"', start + 1);
			if (end == std::string::npos) return {};
			return json.substr(start + 1, end - start - 1);
		}

		size_t end = start;
		while (end < json.size() && json[end] != ',' && json[end] != '}' && !std::isspace(static_cast<unsigned char>(json[end]))) ++end;
		return json.substr(start, end - start);
	}

	bool TryParseUInt(const std::string& value, uint32_t minValue, uint32_t& outValue)
	{
		try
		{
			const int parsed = std::stoi(value);
			outValue = static_cast<uint32_t>(std::max<int>(static_cast<int>(minValue), parsed));
			return true;
		}
		catch (...)
		{
			return false;
		}
	}

	bool TryParseBool(const std::string& raw, bool& out)
	{
		const std::string value = ToLower(raw);
		if (value == "true" || value == "false")
		{
			out = value == "true";
			return true;
		}
		return false;
	}
	}

	std::string ToLower(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
			});
		return text;
	}

	bool IsBackendSupportedOnPlatform(const std::string& backend)
	{
#if defined(_WIN32)
		return backend == "d3d11" || backend == "opengl";
#else
		return backend == "opengl";
#endif
	}

	std::string GetBackendDisplayName(const std::string& backend)
	{
		if (backend == "d3d11") return "Direct3D 11";
		if (backend == "opengl") return "OpenGL";
		return "Unknown";
	}

	void SaveSettings(const std::filesystem::path& file, const AppSettings& settings)
	{
		std::ofstream stream(file);
		stream << "{\n"
			<< "  \"resolution\": {\n"
			<< "    \"width\": " << settings.width << ",\n"
			<< "    \"height\": " << settings.height << "\n"
			<< "  },\n"
			<< "  \"antialiasing\": " << (settings.antialiasing ? "true" : "false") << ",\n"
			<< "  \"vsync\": " << (settings.vsync ? "true" : "false") << ",\n"
			<< "  \"backend\": \"" << settings.backend << "\",\n"
			<< "  \"title\": \"" << settings.title << "\"\n"
			<< "}\n";
	}

	AppSettings LoadSettings(const std::filesystem::path& file)
	{
		AppSettings settings;
		bool shouldRewrite = false;

		const std::string json = ReadTextFile(file);
		if (json.empty())
		{
			settings.backend = OsDefaultBackend;
			SaveSettings(file, settings);
			std::cout << "[Settings] settings.json bulunamadi/gecersiz, varsayilan olusturuldu.\n";
			return settings;
		}

		const std::string width = ExtractJsonValue(json, "width");
		const std::string height = ExtractJsonValue(json, "height");
		const std::string antialiasing = ExtractJsonValue(json, "antialiasing");
		const std::string vsync = ExtractJsonValue(json, "vsync");
		const std::string backend = ToLower(ExtractJsonValue(json, "backend"));
		const std::string title = ExtractJsonValue(json, "title");

		uint32_t parsed = 0;
		if (!width.empty()) { if (TryParseUInt(width, 320, parsed)) settings.width = parsed; else shouldRewrite = true; }
		if (!height.empty()) { if (TryParseUInt(height, 240, parsed)) settings.height = parsed; else shouldRewrite = true; }
		if (!antialiasing.empty() && !TryParseBool(antialiasing, settings.antialiasing)) shouldRewrite = true;
		if (vsync.empty()) shouldRewrite = true; // yeni anahtar: dosyaya eklensin
		else if (!TryParseBool(vsync, settings.vsync)) shouldRewrite = true;
		if (!backend.empty()) settings.backend = backend;
		if (!title.empty()) settings.title = title;

		if (!IsBackendSupportedOnPlatform(settings.backend))
		{
			std::cout << "[Settings] Secilen backend desteklenmiyor: " << settings.backend
				<< ". Varsayilan backend kullanilacak: " << OsDefaultBackend << "\n";
			settings.backend = OsDefaultBackend;
			shouldRewrite = true;
		}

		if (shouldRewrite)
		{
			SaveSettings(file, settings);
			std::cout << "[Settings] Ayar dosyasi guncellendi.\n";
		}
		return settings;
	}
}
