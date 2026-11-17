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
//   --volume <0～1>     全体の音量。0 にすると音をまったく鳴らさない（既定は 0.8）
//   --dump-audio <フォルダ>  計算で作った効果音と BGM を wav に書き出して終了する（音は鳴らさない）
//   --pad-test <秒>     見えないウィンドウで、PS5 のコントローラーから届いたデータを指定の秒数だけログに出す
//   --start boss        ステージを飛ばして、ボス戦から始める（ボスだけ練習したいとき）
//   --difficulty <名前>  難しさ（easy / normal / hard）。タイトル画面でも左右で選べる
//   --bot-test <回数>   ウィンドウも音も出さずに、ボットに最初から最後まで遊ばせて、難しさごとのクリア率などをログに出す。
//                       回数は「難しさ × 腕前」の組み合わせ1つあたりの、遊ばせる回数
//   --bot-mode <名前>   --bot-test の比べ方を変える（無ければ、ふだんの出力）。
//                       force-upgrade = スキルを 1 つ決めて「選択肢に出たら必ず取る」ボットで、8 種類を比べる
//                       no-timing     = タイミング打ちの成功を 0% にしたボットで、ふだんと同じ出力を出す
//   --no-taa            時間方向のアンチエイリアス（TAA）・射影のずらし・ノイズのフレームごとの変化を、まとめて切る
//                       （値を持たない。見比べ用と、問題が出たときの逃げ道）
//   --flicker <回数>    --capture の動かない場面（arena_low など）で、カメラを少しずつ横へ振りながら指定の回数だけ描き、
//                       となり合うフレームの明るさの差（ちらつき）を測ってログに出す。
//                       どこがちらついているかの画像を、--out の名前に _pan<ずれ> を付けて保存する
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
	float GetVolume() const;
	float GetPadTestSec() const;
	bool StartsAtBoss() const;
	const std::string& GetDifficultyName() const;
	uint32_t GetBotTestGames() const;
	const std::string& GetBotTestMode() const;
	const std::string& GetAudioDumpFolder() const;
	bool IsTemporalEnabled() const;
	uint32_t GetFlickerFrames() const;

private:
	bool m_isTemporalEnabled = true;
	uint32_t m_flickerFrames = 0;
	std::string m_captureScene;
	std::string m_debugView = "final";
	std::string m_outputPath = "capture.png";
	uint32_t m_width = DEFAULT_WIDTH;
	uint32_t m_height = DEFAULT_HEIGHT;
	float m_simulateSec = 0.0f;
	uint32_t m_benchmarkFrames = 0;
	uint32_t m_smokeFrames = 0;
	float m_volume = DEFAULT_VOLUME;
	float m_padTestSec = 0.0f;
	std::string m_audioDumpFolder;
	std::string m_startScene;
	std::string m_difficultyName = "normal";
	uint32_t m_botTestGames = 0;
	std::string m_botTestMode;

	static constexpr uint32_t DEFAULT_WIDTH = 1280;
	static constexpr uint32_t DEFAULT_HEIGHT = 720;
	static constexpr float DEFAULT_VOLUME = 0.8f;
};
