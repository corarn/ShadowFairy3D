#pragma once
#include <cstdint>
#include <string>

// 起動時の引数を読んで覚えておく。
//   --capture <画面名>  撮影モード。ウィンドウを出さずに1枚描いて png に保存し、すぐ終了する
//   --view <表示名>     撮影するときの表示（final / albedo / normal / roughness / ao / shadow など）
//   --out <ファイル>    png の保存先
//   --width / --height  描く大きさ
//   --time <秒>         撮影の前に、ゲームをこの秒数だけ進めておく
//   --benchmark <回数>  ウィンドウを出さずに指定の回数だけ描き、1フレームの時間をログに出す
//   --smoke <回数>      見えないウィンドウを作って、遊ぶときと同じ経路で指定の回数だけ動かして終了する
//                       （ウィンドウに映す部分にエラーが無いかを、画面に何も出さずに確かめる用）
class CommandLine
{
public:
	void Parse(int argc, char** argv);

	bool IsCaptureMode() const;
	bool IsBenchmarkMode() const;
	const std::string& GetCaptureScene() const;
	const std::string& GetDebugView() const;
	const std::string& GetOutputPath() const;
	uint32_t GetWidth() const;
	uint32_t GetHeight() const;
	float GetSimulateSec() const;
	uint32_t GetBenchmarkFrames() const;
	uint32_t GetSmokeFrames() const;

private:
	std::string m_captureScene;
	std::string m_debugView = "final";
	std::string m_outputPath = "capture.png";
	uint32_t m_width = DEFAULT_WIDTH;
	uint32_t m_height = DEFAULT_HEIGHT;
	float m_simulateSec = 0.0f;
	uint32_t m_benchmarkFrames = 0;
	uint32_t m_smokeFrames = 0;

	static constexpr uint32_t DEFAULT_WIDTH = 1280;
	static constexpr uint32_t DEFAULT_HEIGHT = 720;
};
