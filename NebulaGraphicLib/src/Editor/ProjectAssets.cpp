#include "ProjectAssets.h"

#include "../Runtime/Core/Paths.h"

#include <algorithm>
#include <fstream>
#include <regex>
#include <sstream>

namespace NebulaApp::ProjectAssets
{
    namespace fs = std::filesystem;

    namespace
    {
        std::string ReadText(const fs::path& p)
        {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream b;
            b << in.rdbuf();
            return b.str();
        }

        std::string Lower(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        bool Inside(const fs::path& relative) { return !relative.empty() && relative.is_relative() && *relative.begin() != fs::path(".."); }

        // URI'deki %XX kaçışları (RFC 3986 §2.1).
        std::string PercentDecode(const std::string& s)
        {
            std::string out;
            for (size_t i = 0; i < s.size(); ++i)
                if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2])))
                {
                    out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
                    i += 2;
                }
                else out += s[i];
            return out;
        }

        // Satır tabanlı OBJ/MTL: anahtarla başlayan satırların değeri. MTL doku satırında seçenekler (-bm 1 ...) dosya adından önce gelir.
        std::vector<std::string> Values(const std::string& text, const std::vector<std::string>& keys, bool lastToken)
        {
            std::vector<std::string> out;
            std::istringstream in(text);
            std::string line;
            while (std::getline(in, line))
            {
                while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
                std::istringstream words(line);
                std::string key;
                words >> key;
                if (std::find(keys.begin(), keys.end(), Lower(key)) == keys.end()) continue;
                std::string value;
                std::getline(words >> std::ws, value);
                if (lastToken && !value.empty() && value[0] == '-') value = value.substr(value.find_last_of(" \t") + 1);
                if (!value.empty()) out.push_back(value);
            }
            return out;
        }

        // Modelin andığı yan dosyalar (model klasörüne göreli).
        std::vector<fs::path> SideFiles(const fs::path& model)
        {
            std::vector<fs::path> out;
            const std::string ext = Lower(model.extension().u8string());
            if (ext == ".gltf")
            {
                const std::string text = ReadText(model);
                static const std::regex uri("\"uri\"\\s*:\\s*\"([^\"]+)\"");
                for (std::sregex_iterator it(text.begin(), text.end(), uri), end; it != end; ++it)
                    if ((*it)[1].str().rfind("data:", 0) != 0) out.push_back(fs::u8path(PercentDecode((*it)[1].str())));
            }
            else if (ext == ".obj")
            {
                for (const std::string& library : Values(ReadText(model), { "mtllib" }, false))
                {
                    const fs::path mtl = fs::u8path(library);
                    out.push_back(mtl);
                    for (const std::string& map : Values(ReadText(model.parent_path() / mtl),
                             { "map_kd", "map_ka", "map_ks", "map_ke", "map_ns", "map_d", "map_bump", "map_pr", "map_pm", "bump", "disp", "decal", "norm", "refl" }, true))
                        out.push_back(mtl.parent_path() / fs::u8path(map));
                }
            }
            std::sort(out.begin(), out.end());
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        }

        bool SameFile(const fs::path& a, const fs::path& b)
        {
            std::error_code ec;
            return fs::file_size(a, ec) == fs::file_size(b, ec) && !ec && ReadText(a) == ReadText(b);
        }
    }

    std::string AdoptModel(const std::string& path, const fs::path& projectRoot, std::vector<std::string>* missing, std::string* error)
    {
        const auto fail = [&](const std::string& message) { if (error) *error = message; return std::string(); };
        std::error_code ec;
        const fs::path source = fs::weakly_canonical(fs::u8path(path), ec);
        const fs::path root = fs::weakly_canonical(projectRoot, ec);
        if (!fs::is_regular_file(source, ec)) return fail("Dosya yok: " + path);
        if (const fs::path inside = source.lexically_relative(root); Inside(inside)) return inside.generic_u8string();

        // Aynı ada başka bir model yerleşmişse yeni klasör adı aranır; aynı dosyaysa o kopya kullanılır.
        const std::string stem = source.stem().u8string();
        fs::path folder;
        for (int i = 1; i <= 999; ++i)
        {
            folder = root / "Assets" / "Models" / fs::u8path(i == 1 ? stem : stem + "_" + std::to_string(i));
            if (!fs::exists(folder, ec)) break;
            if (fs::is_regular_file(folder / source.filename(), ec) && SameFile(folder / source.filename(), source)) break;
            if (i == 999) return fail("Assets/Models altında boş ad bulunamadı: " + stem);
        }
        fs::create_directories(folder, ec);
        if (ec) return fail("Klasör oluşturulamadı: " + folder.u8string());
        fs::copy_file(source, folder / source.filename(), fs::copy_options::overwrite_existing, ec);
        if (ec) return fail("Kopyalanamadı: " + source.u8string() + " (" + ec.message() + ")");
        for (const fs::path& side : SideFiles(source))
        {
            const fs::path relative = side.lexically_normal(), from = source.parent_path() / relative;
            if (!Inside(relative) || !fs::is_regular_file(from, ec)) { if (missing) missing->push_back(side.generic_u8string()); continue; }
            fs::create_directories((folder / relative).parent_path(), ec);
            fs::copy_file(from, folder / relative, fs::copy_options::overwrite_existing, ec);
            if (ec && missing) missing->push_back(side.generic_u8string());
        }
        return (folder / source.filename()).lexically_relative(root).generic_u8string();
    }

    fs::path EditorResources()
    {
        const fs::path exe = Paths::ExecutableDirectory();
        std::error_code ec;
        for (const fs::path& c : { exe / "Editor", exe.parent_path(), exe.parent_path().parent_path() })   // çıktı, SDK/bin, x64/Release
            if (fs::is_directory(c / "Assets" / "Objects", ec)) return c;
        return {};
    }

    std::vector<std::string> SceneFiles(const fs::path& projectRoot)
    {
        std::vector<std::string> out;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(projectRoot / "Scenes", ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file() && it->path().extension() == ".nscene") out.push_back(it->path().lexically_relative(projectRoot).generic_u8string());
        std::sort(out.begin(), out.end());
        return out;
    }
}
