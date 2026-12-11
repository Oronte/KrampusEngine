#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "EditorThumbnails.h"
#include "Core/AssetPack.h"
#include "Core/ContentPath.h"
#include "Graphics/Resources/AnimationAsset.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include <SFML/Audio.hpp>
#include <imgui.h>
#include <optional>
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The pictures of the files that have more than a badge (animation frames, shape outline, font sample, sound waveform), and the
// Preview panel of a browser: the selected file large, with what can be read from it. Everything here is read once and kept per path;
// the watcher's ForgetPreview drops what changed.

namespace
{
	struct AnimationInfo
	{
		std::string			texture;		// a path in Content
		std::string			textureName;	// as the animation names it
		std::vector<IRect>	frames;			// of the first clip that has frames
		float				duration	= 1.f;
		std::size_t			clips		= 0;
	};

	struct ShapeInfo
	{
		std::vector<std::vector<ImVec2>>	parts;		// convex parts, in 0..1 of the square
		std::size_t							points	= 0;
	};

	struct AudioInfo
	{
		std::vector<float>	peaks;			// 0..1, a bar each
		float				seconds		= 0.f;
		unsigned			channels	= 0;
		unsigned			rate		= 0;
	};

	struct FontInfo
	{
		std::unique_ptr<sf::Texture>	sample;		// "Aa" in the font
		std::string						family;
	};

	struct PreviewState
	{
		std::unordered_map<std::string, std::optional<AnimationInfo>>	animations;
		std::unordered_map<std::string, std::optional<ShapeInfo>>		shapes;
		std::unordered_map<std::string, std::optional<AudioInfo>>		sounds;
		std::unordered_map<std::string, std::optional<FontInfo>>		fonts;
		std::vector<std::unique_ptr<sf::Texture>>						retired;	// font samples forgotten during a frame
		int																retiredFrame = -1;

		// The sound being listened to in a Preview panel.
		std::string									playingPath;
		std::unique_ptr<sf::SoundBuffer>			buffer;
		std::optional<sf::Sound>					sound;
	} state;

	constexpr std::uintmax_t MAX_AUDIO_FILE = 24u * 1024u * 1024u;

	const AnimationInfo* AnimationOf(const std::string& _path)
	{
		auto [_it, _new] = state.animations.try_emplace(_path);
		if (!_new) return _it->second ? &*_it->second : nullptr;
		AnimationAsset _asset;
		if (!AnimationAsset::Load(ContentPath::AssetNameOf(_path), _asset)) return nullptr;
		AnimationInfo _info;
		_info.texture = _asset.texture.empty() ? std::string() : ContentPath::Resolve("Textures", _asset.texture).generic_string();
		_info.textureName = _asset.texture;
		_info.clips = _asset.clips.size();
		for (const AnimationClip& _clip : _asset.clips)
			if (_clip.frameCount > 0)
			{
				_info.frames = _clip.ToData().sprites;
				_info.duration = std::max(0.05f, static_cast<float>(_clip.duration));
				break;
			}
		_it->second = std::move(_info);
		return &*_it->second;
	}

	const ShapeInfo* ShapeOf(const std::string& _path)
	{
		auto [_it, _new] = state.shapes.try_emplace(_path);
		if (!_new) return _it->second ? &*_it->second : nullptr;
		const Polygon2D& _polygon = ShapeAssets::Get(ContentPath::AssetNameOf(_path));
		if (_polygon.points.size() < 3) return nullptr;
		float _minX = FLT_MAX, _minY = FLT_MAX, _maxX = -FLT_MAX, _maxY = -FLT_MAX;
		for (const FVector2& _p : _polygon.points)
		{
			_minX = std::min(_minX, _p.x); _maxX = std::max(_maxX, _p.x);
			_minY = std::min(_minY, _p.y); _maxY = std::max(_maxY, _p.y);
		}
		const float _span = std::max({ _maxX - _minX, _maxY - _minY, 0.0001f });
		const float _offsetX = (_span - (_maxX - _minX)) * 0.5f, _offsetY = (_span - (_maxY - _minY)) * 0.5f;	// centered in the square
		ShapeInfo _info;
		_info.points = _polygon.points.size();
		for (const std::vector<FVector2>& _part : _polygon.ConvexParts())
		{
			std::vector<ImVec2>& _out = _info.parts.emplace_back();
			for (const FVector2& _p : _part) _out.emplace_back((_p.x - _minX + _offsetX) / _span, (_p.y - _minY + _offsetY) / _span);
		}
		_it->second = std::move(_info);
		return &*_it->second;
	}

	const AudioInfo* AudioOf(const std::string& _path)
	{
		auto [_it, _new] = state.sounds.try_emplace(_path);
		if (!_new) return _it->second ? &*_it->second : nullptr;
		std::error_code _error;
		const std::filesystem::path _disk = AssetPack::DiskPath(_path);
		if (std::filesystem::file_size(_disk, _error) > MAX_AUDIO_FILE || _error) return nullptr;	// a long music: no waveform
		sf::SoundBuffer _buffer;
		if (!_buffer.loadFromFile(_disk)) return nullptr;
		AudioInfo _info;
		_info.seconds = _buffer.getDuration().asSeconds();
		_info.channels = _buffer.getChannelCount();
		_info.rate = _buffer.getSampleRate();
		const std::int16_t* _samples = _buffer.getSamples();
		const std::uint64_t _count = _buffer.getSampleCount();
		constexpr int BARS = 48;
		_info.peaks.assign(BARS, 0.f);
		for (std::uint64_t _i = 0; _i < _count; ++_i)
		{
			const int _bar = static_cast<int>(_i * BARS / std::max<std::uint64_t>(_count, 1));
			_info.peaks[_bar] = std::max(_info.peaks[_bar], std::abs(static_cast<float>(_samples[_i])) / 32768.f);
		}
		_it->second = std::move(_info);
		return &*_it->second;
	}

	const FontInfo* FontOf(const std::string& _path)
	{
		auto [_it, _new] = state.fonts.try_emplace(_path);
		if (!_new) return _it->second ? &*_it->second : nullptr;
		sf::Font _font;
		if (!_font.openFromFile(AssetPack::DiskPath(_path))) return nullptr;
		sf::RenderTexture _target;
		if (!_target.resize({ 128u, 128u })) return nullptr;
		_target.setSmooth(true);
		sf::Text _text(_font, "Aa", 64);
		const sf::FloatRect _bounds = _text.getLocalBounds();
		_text.setPosition({ (128.f - _bounds.size.x) * 0.5f - _bounds.position.x, (128.f - _bounds.size.y) * 0.5f - _bounds.position.y });
		_target.clear(sf::Color::Transparent);
		_target.draw(_text);
		_target.display();
		FontInfo _info;
		_info.sample = std::make_unique<sf::Texture>(_target.getTexture());
		_info.sample->setSmooth(true);
		_info.family = _font.getInfo().family;
		_it->second = std::move(_info);
		return &*_it->second;
	}

	void DrawFitted(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const sf::Texture& _texture, const ImVec2& _uv0, const ImVec2& _uv1, const ImVec2& _pixels)
	{
		if (_pixels.x <= 0.f || _pixels.y <= 0.f) return;
		const float _scale = std::min((_max.x - _min.x) / _pixels.x, (_max.y - _min.y) / _pixels.y);
		const ImVec2 _half(_pixels.x * _scale * 0.5f, _pixels.y * _scale * 0.5f);
		const ImVec2 _center((_min.x + _max.x) * 0.5f, (_min.y + _max.y) * 0.5f);
		_draw->AddImage(TextureId(_texture), ImVec2(_center.x - _half.x, _center.y - _half.y), ImVec2(_center.x + _half.x, _center.y + _half.y), _uv0, _uv1);
	}

	std::string Seconds(const float& _seconds)
	{
		char _buffer[32];
		if (_seconds < 60.f) std::snprintf(_buffer, sizeof(_buffer), "%.2f s", _seconds);
		else std::snprintf(_buffer, sizeof(_buffer), "%d min %02d s", static_cast<int>(_seconds) / 60, static_cast<int>(_seconds) % 60);
		return _buffer;
	}

	void Row(const char* _label, const std::string& _value, const char* _tooltip = nullptr)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextDisabled("%s", _label);
		ImGui::TableNextColumn();
		ImGui::TextWrapped("%s", _value.c_str());
		if (_tooltip) EditorUI::Tooltip(_tooltip);
	}

	void StopSound()
	{
		state.sound.reset();
		state.buffer.reset();
		state.playingPath.clear();
	}
}

bool ContentInternal::DrawThumbnail(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::path& _path, const AssetType* _type, const bool& _animate)
{
	if (!state.retired.empty() && state.retiredFrame != ImGui::GetFrameCount()) state.retired.clear();
	if (!_type) return false;
	const std::string _key = _path.generic_string();
	const ImU32 _back = ImGui::GetColorU32(ImGuiCol_FrameBg);

	if (_type->id == "Animation")
	{
		const AnimationInfo* _info = AnimationOf(_key);
		if (!_info || _info->texture.empty() || _info->frames.empty()) return false;
		sf::Texture* _texture = ThumbnailOf(_info->texture, ThumbnailLoad::Budget);
		if (!_texture) return false;
		_draw->AddRectFilled(_min, _max, _back, 5.f);
		std::size_t _frame = 0;	// the first frame; the clip plays while the mouse is over it (not with Reduced Motion)
		if (_animate && EditorUI::MotionScale() > 0.f)
			_frame = static_cast<std::size_t>(ImGui::GetTime() / (_info->duration / static_cast<float>(_info->frames.size()))) % _info->frames.size();
		const IVector2 _at = _info->frames[_frame].GetPosition(), _pixels = _info->frames[_frame].GetSize();
		const sf::Vector2f _size(_texture->getSize());
		DrawFitted(_draw, _min, _max, *_texture,
			ImVec2(static_cast<float>(_at.x) / _size.x, static_cast<float>(_at.y) / _size.y),
			ImVec2(static_cast<float>(_at.x + _pixels.x) / _size.x, static_cast<float>(_at.y + _pixels.y) / _size.y),
			ImVec2(static_cast<float>(_pixels.x), static_cast<float>(_pixels.y)));
		return true;
	}
	if (_type->id == "Shape")
	{
		const ShapeInfo* _info = ShapeOf(_key);
		if (!_info) return false;
		_draw->AddRectFilled(_min, _max, _back, 5.f);
		const float _inset = (_max.x - _min.x) * 0.12f;
		const ImVec2 _a(_min.x + _inset, _min.y + _inset);
		const float _side = std::min(_max.x - _min.x, _max.y - _min.y) - _inset * 2.f;
		const ImU32 _color = EditorTheme::GetU32(_type->color);
		for (const std::vector<ImVec2>& _part : _info->parts)
		{
			std::vector<ImVec2> _points;
			for (const ImVec2& _p : _part) _points.emplace_back(_a.x + _p.x * _side, _a.y + _p.y * _side);
			_draw->AddConvexPolyFilled(_points.data(), static_cast<int>(_points.size()), (_color & 0x00FFFFFF) | 0x90000000);
			_draw->AddPolyline(_points.data(), static_cast<int>(_points.size()), _color, ImDrawFlags_Closed, 1.5f);
		}
		return true;
	}
	if (_type->id == "Font")
	{
		const FontInfo* _info = FontOf(_key);
		if (!_info || !_info->sample) return false;
		_draw->AddRectFilled(_min, _max, _back, 5.f);
		DrawFitted(_draw, _min, _max, *_info->sample, ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), ImVec2(128.f, 128.f));	// the copy of a displayed render texture is upright
		return true;
	}
	if (_type->id == "Audio")
	{
		const AudioInfo* _info = AudioOf(_key);
		if (!_info || _info->peaks.empty()) return false;
		_draw->AddRectFilled(_min, _max, _back, 5.f);
		const ImU32 _color = EditorTheme::GetU32(_type->color);
		const float _w = (_max.x - _min.x) / static_cast<float>(_info->peaks.size());
		const float _middle = (_min.y + _max.y) * 0.5f, _height = (_max.y - _min.y) * 0.42f;
		for (std::size_t _i = 0; _i < _info->peaks.size(); ++_i)
		{
			const float _x = _min.x + _w * (static_cast<float>(_i) + 0.5f);
			const float _h = std::max(1.f, _info->peaks[_i] * _height);
			_draw->AddLine(ImVec2(_x, _middle - _h), ImVec2(_x, _middle + _h), _color, std::max(1.f, _w * 0.6f));
		}
		return true;
	}
	return false;
}

void ContentInternal::ForgetPreview(const std::filesystem::path& _path)
{
	const std::string _key = _path.generic_string();
	InvalidateThumbnail(_path);
	state.animations.erase(_key);
	state.shapes.erase(_key);
	state.sounds.erase(_key);
	if (const auto _font = state.fonts.find(_key); _font != state.fonts.end())
	{
		if (_font->second && _font->second->sample) state.retired.push_back(std::move(_font->second->sample));
		state.retiredFrame = ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0;
		state.fonts.erase(_font);
	}
	if (state.playingPath == _key) StopSound();
	// A texture used by animations: their frames are read again too (cheap).
	if (const AssetType* _type = AssetTypes::Of(_path); _type && _type->id == "Texture") state.animations.clear();
}

void ContentInternal::ClearPreviews()
{
	StopSound();
	state.animations.clear();
	state.shapes.clear();
	state.sounds.clear();
	state.fonts.clear();
	state.retired.clear();
}

void ContentInternal::DrawPreviewPanel(EditorContext& _context, BrowserState& _browser)
{
	const AssetRecord* _record = _browser.selected.empty() ? nullptr : ContentIndex().Find(_browser.selected);
	if (!_record)
	{
		ImGui::TextDisabled("Select a file to see it here.");
		const std::size_t _count = ItemsOf(_browser).size();
		ImGui::TextDisabled("%s: %zu item%s", PrintablePath(_browser.current).c_str(), _count, _count == 1 ? "" : "s");
		return;
	}
	const AssetType* _type = _record->folder ? &AssetTypes::Folder() : AssetTypes::OfExtension(_record->extension);

	// The picture, as wide as the panel; an animation plays here.
	const float _side = std::max(48.f, std::min({ ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y * 0.45f, 256.f }));	// leaves room for the details in a short panel
	const ImVec2 _min = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(_side, _side));
	DrawIcon(ImGui::GetWindowDrawList(), _min, ImVec2(_min.x + _side, _min.y + _side), _record->path, _type, true);

	ImGui::TextWrapped("%s", _record->name.c_str());
	if (_type) ImGui::TextColored(EditorTheme::Get(_type->color), "%s", _type->label.c_str());
	else ImGui::TextDisabled("File");

	if (ImGui::BeginTable("##details", 2, ImGuiTableFlags_SizingFixedFit))
	{
		ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
		Row("Folder", _record->parent);
		if (!_record->folder)
		{
			Row("Asset name", ContentPath::AssetNameOf(_record->path), "The name scenes, properties and code use for this file.");
			Row("Size", FileSizeText(_record->size));
		}
		Row("Modified", DateText(_record->modified));

		const std::string _id = _type ? _type->id : std::string();
		if (_record->folder)
			Row("Contains", std::to_string(ContentIndex().ChildrenOf(_record->path).size()) + " items");
		else if (_id == "Texture")
		{
			if (const sf::Texture* _texture = ThumbnailOf(_record->path, ThumbnailLoad::Budget))
				Row("Pixels", std::to_string(_texture->getSize().x) + " x " + std::to_string(_texture->getSize().y));
		}
		else if (_id == "Audio")
		{
			if (const AudioInfo* _info = AudioOf(_record->path))
			{
				Row("Length", Seconds(_info->seconds));
				Row("Format", std::to_string(_info->rate) + " Hz, " + (_info->channels == 1 ? "mono" : _info->channels == 2 ? "stereo" : std::to_string(_info->channels) + " channels"));
			}
			else Row("Length", "not read (file over 24 MB)");
		}
		else if (_id == "Animation")
		{
			if (const AnimationInfo* _info = AnimationOf(_record->path))
			{
				Row("Clips", std::to_string(_info->clips));
				Row("First clip", std::to_string(_info->frames.size()) + " frames, " + Seconds(_info->duration));
				Row("Sprite sheet", _info->textureName.empty() ? std::string("(none)") : _info->textureName);
			}
		}
		else if (_id == "Shape")
		{
			if (const ShapeInfo* _info = ShapeOf(_record->path)) Row("Points", std::to_string(_info->points) + " (" + std::to_string(_info->parts.size()) + " convex parts)");
		}
		else if (_id == "Font")
		{
			if (const FontInfo* _info = FontOf(_record->path)) Row("Family", _info->family);
		}
		ImGui::EndTable();
	}

	ImGui::Spacing();
	if (ImGui::Button(_record->folder ? "Open Folder" : "Open")) { if (_record->folder) _browser.openFolder = _record->path; else OpenAsset(_context, _record->path); }
	EditorUI::Tooltip(_record->folder ? "Shows this folder." : "Opens it in its editor.");
	ImGui::SameLine();
	if (ImGui::Button("Explorer")) ShowInExplorer(_record->path);
	EditorUI::Tooltip("Shows it in Windows Explorer.");
	if (_type && _type->id == "Audio")
	{
		ImGui::SameLine();
		const bool _playing = state.playingPath == _record->path && state.sound && state.sound->getStatus() == sf::Sound::Status::Playing;
		if (ImGui::Button(_playing ? Icons::Label(Icons::Stop, "Stop").c_str() : Icons::Label(Icons::Play, "Play").c_str()))
		{
			StopSound();
			if (!_playing)
			{
				state.buffer = std::make_unique<sf::SoundBuffer>();
				if (state.buffer->loadFromFile(AssetPack::DiskPath(_record->path)))
				{
					state.sound.emplace(*state.buffer);
					state.sound->play();
					state.playingPath = _record->path;
				}
				else state.buffer.reset();
			}
		}
		EditorUI::Tooltip("Listens to the sound here (not in the game).");
	}
}
