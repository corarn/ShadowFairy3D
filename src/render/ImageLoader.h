#pragma once
#include <cstdint>
#include <string>
#include <d3d11.h>
#include <wrl/client.h>

// 画像1枚ぶん（GPU に置いた絵と、その大きさ）
struct ImageTexture
{
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
	uint32_t width = 0;
	uint32_t height = 0;
};

// 画像ファイル（.sft）を読んで、描ける形（テクスチャ）にする。
// .sft は、このゲーム専用の単純な形式。tools/convert_text_images.py が PNG から作る。
//
// ファイルの中身（数値はすべてリトルエンディアン）
//   4 バイト      目印の文字 "SFT1"
//   uint32        幅
//   uint32        高さ
//   幅×高さ×4     色（1ピクセル 4 バイト：赤・緑・青・不透明度）。左上から右へ
//
// ファイルが無い・壊れているときは、落ちずに false を返して理由をログに出す。
class ImageLoader
{
public:
	ImageLoader() = delete;

	// path のファイルを読んで image を作る。小さく表示してもちらつかないよう、縮小版（ミップマップ）も作る
	static bool Load(ID3D11Device* device, ID3D11DeviceContext* context, const std::wstring& path, ImageTexture& image);

private:
	static constexpr char MAGIC[4] = { 'S', 'F', 'T', '1' };
	static constexpr uint64_t HEADER_BYTE_COUNT = 12;
	static constexpr uint32_t BYTES_PER_PIXEL = 4;

	// これより大きい数が書いてあったら、壊れたファイルとみなす（巨大なメモリを確保しようとして落ちるのを防ぐ）
	static constexpr uint32_t MAX_SIDE_LENGTH = 8192;
};
