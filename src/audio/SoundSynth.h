#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "audio/SoundId.h"

class Random;

// 効果音と BGM の波形を、全部計算で作る（音声ファイルを1つも読まない）。
// 音は「スピーカーの押し引きの量を、1秒に 48000 個ならべた数字の列」。この数字の列（波形）を作って返すのが役目で、鳴らすのは AudioPlayer。
// どの音も、次の3つの部品の足し算でできている。
//   Tone  … 高さのある音（サイン波）。高さを滑らせたり、FM（別の波で高さを細かく揺らして、金属っぽい響きを足す方法）を掛けたりできる
//   Noise … 高さのない「ザー」という音。フィルタ（高い成分や低い成分を削る処理）を通して、爆発や破裂の質感にする
//   Echo  … やまびこ。遅らせた音を小さく重ねて、広がりを出す
class SoundSynth
{
public:
	SoundSynth() = delete;

	// 効果音1つぶんの波形。モノラルで、値は -1～1。最後は必ず無音まで小さくなって終わる
	static std::vector<float> Generate(SoundId id);

	// BGM。終わりと始まりがつながっているので、繰り返して鳴らしても継ぎ目が聞こえない
	static std::vector<float> GenerateMusicLoop();

	// ログやファイル名に使う英語の名前（例：ring_hit）
	static const char* GetName(SoundId id);

	// 1秒ぶんの数字の個数（サンプルレート）。AudioPlayer と WavWriter もこの値を使う
	static constexpr uint32_t SAMPLE_RATE = 48000;

private:
	// 高さのある音1本ぶんの設計図
	struct Tone
	{
		float startSec = 0.0f;			// 鳴り始める時刻
		float lengthSec = 0.0f;			// 鳴らす長さ。0 なら decaySec から自動で決める（ほぼ無音になるまで）
		float frequency = 440.0f;		// 鳴り始めの高さ（Hz ＝ 1秒に波が何回くり返すか）
		float endFrequency = 0.0f;		// ここへ向かって高さを滑らせる。0 なら高さを変えない
		float glideSec = 0.0f;			// 高さを滑らせるのにかける時間。0 なら鳴っている間ずっと
		float amplitude = 1.0f;			// 大きさ
		float attackSec = 0.002f;		// 立ち上がりにかける時間。0 にすると「プチッ」という雑音が出るので、必ず少しかける
		float decaySec = 0.0f;			// この秒数ごとに音量が約 37% になる。0 なら小さくならない（伸ばす音）
		float releaseSec = 0.01f;		// 最後に無音まで下げるのにかける時間
		float fmRatio = 0.0f;			// 高さを揺らす波の速さ（この音の高さの何倍か）。0 なら FM を使わない
		float fmDepth = 0.0f;			// 揺らす深さ。大きいほど音が明るく、にごる
		float fmDecaySec = 0.0f;		// 揺れが弱まる速さ。鳴り始めだけ明るくしたいときに使う。0 なら弱まらない
		bool wrapsAround = false;		// はみ出した分を頭へ回り込ませる。ループする曲の継ぎ目をなくすために使う
	};

	// 高さのない音（ノイズ）1つぶんの設計図
	struct Noise
	{
		float startSec = 0.0f;
		float lengthSec = 0.0f;			// 0 なら decaySec から自動で決める
		float amplitude = 1.0f;
		float attackSec = 0.001f;
		float decaySec = 0.05f;
		float lowpassHz = 4000.0f;		// これより高い成分を削る（数字が小さいほど、こもった音になる）
		float endLowpassHz = 0.0f;		// ここへ向かって削る高さを動かす。0 なら動かさない
		float highpassHz = 0.0f;		// これより低い成分を削る（数字が大きいほど、軽くて細い音になる）。0 なら削らない
	};

	// 倍音（基音といっしょに鳴る、より高い音）1本ぶん。楽器らしい音色は、この組み合わせで決まる
	struct Partial
	{
		float ratio;		// 基音の何倍の高さか
		float amplitude;	// 基音に対する大きさ
		float decayScale;	// 消える速さ。1 より小さいほど基音より早く消える（高い音ほど早く消えるのが自然）
	};

	static std::vector<float> MakeRingHit();
	static std::vector<float> MakeBulletHit();
	static std::vector<float> MakeEnemyKilled();
	static std::vector<float> MakePlayerHurt();
	static std::vector<float> MakePlayerShot();
	static std::vector<float> MakeEnemyShot();
	static std::vector<float> MakeAoeStarted();
	static std::vector<float> MakeAoeExploded();
	static std::vector<float> MakeStageCleared();
	static std::vector<float> MakeUpgradeChosen();
	static std::vector<float> MakeGameOver();
	static std::vector<float> MakeGameCleared();
	static std::vector<float> MakeLightning();
	static std::vector<float> MakeShockwave();
	static std::vector<float> MakeCursorMoved();
	static std::vector<float> MakeBossWindup();
	static std::vector<float> MakeBossSlam();
	static std::vector<float> MakeBossRoar();
	static std::vector<float> MakeBossBreak();
	static std::vector<float> MakeGimmickCleared();
	static std::vector<float> MakeShardCollected();
	static std::vector<float> MakeFusionReady();
	static std::vector<float> MakeFusionStarted();
	static std::vector<float> MakeFusionEnded();
	static std::vector<float> MakeDodged();
	// step は、続けて拾った段（0～ORB_PITCH_STEP_COUNT-1）。1 段ごとに全音（半音 2 つ）高くする
	static std::vector<float> MakeOrbCollected(int step);
	static std::vector<float> MakeLevelUp();
	static std::vector<float> MakeTimingHit();
	static std::vector<float> MakeKillHeavy();
	// step は、まとめて倒した段（0 = 2 体 … MULTI_KILL_STEP_COUNT-1 = 5 体以上）
	static std::vector<float> MakeMultiKill(int step);
	static std::vector<float> MakeTurretFire();
	static std::vector<float> MakeShellFizzle();
	static std::vector<float> MakeTimingCharged();
	static std::vector<float> MakeBossBreakHit();
	static std::vector<float> MakePlayerHurtDouble();

	// 食らった音の 3 つの層。PlayerHurt と、2 体が同時に食らった音で、同じ部品を使い回す
	// 頭の割れる高い音（ガラスの「パキッ」と金属の「ギャッ」）。amplitude は層全体の大きさ
	static void AddHurtCrack(std::vector<float>& buffer, float startSec, float amplitude, Random& random);
	// 腹に響く低い「ドン」。frequency から endFrequency へ落とし、小さいスピーカー用に 2 倍・4 倍の高さも重ねる
	static void AddHurtBoom(std::vector<float>& buffer, float frequency, float endFrequency, float amplitude, float decaySec);
	// 半音でぶつかる 2 音を、そろって下へ滑らせる。note は低い方の鍵盤の番号
	static void AddHurtFall(std::vector<float>& buffer, float startSec, int note, float lengthSec, float amplitude);

	// BGM の2つのパート。パッド＝長く伸ばす、やわらかい和音。アルペジオ＝和音を1音ずつ順に鳴らすこと
	static void AddMusicPad(std::vector<float>& buffer);
	static void AddMusicArpeggio(std::vector<float>& buffer);

	// よく決める4つ（いつ・高さ・大きさ・消える速さ）だけを入れた Tone を作る。残りは呼んだ側で書き足す
	static Tone MakeTone(float startSec, float frequency, float amplitude, float decaySec);

	// 部品を波形に足す。ループしない音では、長さが足りなければ後ろを無音で伸ばしてから足す
	static void AddTone(std::vector<float>& buffer, const Tone& tone);
	static void AddPartials(std::vector<float>& buffer, const Tone& baseTone, const Partial* partials, size_t partialCount);
	static void AddChime(std::vector<float>& buffer, float startSec, float frequency, float amplitude, float decaySec);
	static void AddNoise(std::vector<float>& buffer, const Noise& noise, Random& random);
	static void AddEcho(std::vector<float>& buffer, float delaySec, float feedback, bool wrapsAround);

	// 大きすぎる山をなめらかに丸める。爆発や衝撃に「つぶれた」迫力が出る
	static void SoftClip(std::vector<float>& buffer, float drive);

	// 仕上げ。中心のずれを取り、効果音は両端を無音までなめらかに下げてから、一番大きい所を peak に合わせる
	static void FinishEffect(std::vector<float>& buffer, float peak);
	static void FinishLoop(std::vector<float>& buffer, float peak);
	static void Normalize(std::vector<float>& buffer, float peak);

	// ピアノの鍵盤の番号（ラ = 69。1つ上がるごとに半音高い）を Hz に直す
	static float NoteFrequency(int note);

	// 0→1 へ、最初と最後がゆるやかな S 字で上がるカーブ（progress は 0～1）。音量をまっすぐ上げるより、切り替わりが耳につかない
	static float FadeCurve(float progress);

	// フィルタの「なじませ具合」。0 に近いほど前の値を引きずる（＝高い成分が強く削られる）
	static float SmoothingAmount(float cutoffHz);

	// 1サンプルごとに掛ける数。これを掛け続けると、timeSec たったときに約 37% になる
	static float DecayPerSample(float timeSec);
	static size_t ToSampleCount(float sec);

	static constexpr float PI = 3.14159265f;
	static constexpr float TWO_PI = PI * 2.0f;
	static constexpr float SAMPLE_RATE_F = static_cast<float>(SAMPLE_RATE);

	// decaySec の何倍の時間で鳴らし終えるか。6.5 倍たつと音量は約 1/660 で、もう聞こえない
	static constexpr float DECAY_TO_SILENCE = 6.5f;

	// 効果音の両端にかける、念のためのフェード（音量をなめらかに 0 へつなぐこと）
	static constexpr float EDGE_FADE_IN_SEC = 0.0005f;
	static constexpr float EDGE_FADE_OUT_SEC = 0.02f;

	// これより低い成分は聞こえず、波形の中心をずらすだけなので削る
	static constexpr float DC_CUT_HZ = 20.0f;

	// やまびこは3回まで。元の音より少しこもらせると、遠くから返ってくるように聞こえる
	static constexpr int   ECHO_REPEAT_COUNT = 3;
	static constexpr float ECHO_LOWPASS_HZ = 2600.0f;

	// ノイズ用の乱数の種。固定なので、何度作っても同じ波形になる
	static constexpr uint32_t NOISE_SEED = 20261113;
	static constexpr float NOISE_RELEASE_SEC = 0.01f;

	// ノイズの音量を持ち上げる量を決める係数（π/2）。ローパスを2回通した後に残る成分の幅が「削る高さ × π/4」になることから来ている
	static constexpr float NOISE_BANDWIDTH_FACTOR = PI * 0.5f;

	// --- 音ごとの大きさ（波形の一番大きい所の値。1 が上限） ---
	// 何度も続けて鳴る音ほど小さく、めったに鳴らない大事な音ほど大きくしてある。音量のバランスを変えたいときはここを直す
	static constexpr float RING_HIT_PEAK = 0.55f;
	static constexpr float BULLET_HIT_PEAK = 0.40f;
	static constexpr float ENEMY_KILLED_PEAK = 0.60f;
	// 食らった音は、いちばん「まずい！」と分かる音なので、全部の効果音の中でいちばん大きく（割れない上限 0.95 との間は空けておく）
	static constexpr float PLAYER_HURT_PEAK = 0.85f;
	// 2 体とも食らった音。PlayerHurt よりほんの少しだけ大きく（重さと長さで差をつけるので、最大値はほぼ同じでよい）
	static constexpr float PLAYER_HURT_DOUBLE_PEAK = 0.88f;
	static constexpr float PLAYER_SHOT_PEAK = 0.26f;
	static constexpr float ENEMY_SHOT_PEAK = 0.34f;
	static constexpr float AOE_STARTED_PEAK = 0.17f;
	static constexpr float AOE_EXPLODED_PEAK = 0.45f;
	static constexpr float STAGE_CLEARED_PEAK = 0.55f;
	static constexpr float UPGRADE_CHOSEN_PEAK = 0.50f;
	static constexpr float GAME_OVER_PEAK = 0.65f;
	static constexpr float GAME_CLEARED_PEAK = 0.65f;
	static constexpr float LIGHTNING_PEAK = 0.42f;
	static constexpr float SHOCKWAVE_PEAK = 0.40f;
	static constexpr float CURSOR_MOVED_PEAK = 0.30f;
	static constexpr float BOSS_WINDUP_PEAK = 0.26f;
	static constexpr float BOSS_SLAM_PEAK = 0.62f;
	static constexpr float BOSS_ROAR_PEAK = 0.55f;
	static constexpr float BOSS_BREAK_PEAK = 0.60f;
	static constexpr float GIMMICK_CLEARED_PEAK = 0.42f;
	static constexpr float SHARD_COLLECTED_PEAK = 0.36f;
	static constexpr float FUSION_READY_PEAK = 0.50f;
	static constexpr float FUSION_STARTED_PEAK = 0.65f;
	static constexpr float FUSION_ENDED_PEAK = 0.40f;
	static constexpr float DODGED_PEAK = 0.34f;
	// 玉はたくさん拾うので、かけらの音より小さく
	static constexpr float ORB_COLLECTED_PEAK = 0.26f;
	static constexpr float LEVEL_UP_PEAK = 0.55f;
	// タイミング打ちは 0.4～1 秒ごとに決まりうるので、リングの命中の音より小さく
	static constexpr float TIMING_HIT_PEAK = 0.40f;
	// 大きい敵を倒した音。小さい敵の「ポン」より少しだけ大きく、ボスの「ズシン」と同じくらいにする（数は少ないので、目立ってよい）
	static constexpr float KILL_HEAVY_PEAK = 0.62f;
	// まとめて倒した音。いちばん下の段はタイミング打ちと同じ大きさにして、段が上がるごとに少しずつ大きくする（5 体でリングの命中と同じくらい）
	static constexpr int   MULTI_KILL_STEP_COUNT = 4;
	static constexpr float MULTI_KILL_PEAK = 0.40f;
	static constexpr float MULTI_KILL_PEAK_PER_STEP = 0.04f;
	// 砲台が撃った音。敵の弾の音より少しだけ大きく（数が少なく、よけるための合図なので）
	static constexpr float TURRET_FIRE_PEAK = 0.38f;
	// 砲弾・予告が消えた音。「もう大丈夫」と分かればよいので、軽く小さく（予告円が出た音と同じくらいの控えめさ）
	static constexpr float SHELL_FIZZLE_PEAK = 0.28f;
	// 切り札がたまった音。何度も鳴るので、経験値の玉の音と同じくらい小さく
	static constexpr float TIMING_CHARGED_PEAK = 0.28f;
	// ボスを止めた一撃。BossBreak（0.60）と同時に鳴るので、足して割れないよう BossSlam よりわずかに小さく
	static constexpr float BOSS_BREAK_HIT_PEAK = 0.58f;
	// 続けて拾った玉の音を、1 段ごとに何半音上げるか
	static constexpr int   ORB_PITCH_SEMITONES_PER_STEP = 2;
	static constexpr float MUSIC_PEAK = 0.50f;

	// --- 音の高さ（鍵盤の番号。数字は「何オクターブ目か」で、A4 が 440Hz のラ） ---
	static constexpr int   NOTE_A4 = 69;
	static constexpr float NOTE_A4_HZ = 440.0f;
	static constexpr float NOTES_PER_OCTAVE = 12.0f;
	static constexpr int   NOTE_G2 = 43;
	static constexpr int   NOTE_A2 = 45;
	static constexpr int   NOTE_BB2 = 46;	// BB は「シのフラット（半音低いシ）」
	static constexpr int   NOTE_D3 = 50;
	static constexpr int   NOTE_E3 = 52;
	static constexpr int   NOTE_F3 = 53;
	static constexpr int   NOTE_G3 = 55;
	static constexpr int   NOTE_A3 = 57;
	static constexpr int   NOTE_BB3 = 58;
	static constexpr int   NOTE_D4 = 62;
	static constexpr int   NOTE_E4 = 64;
	static constexpr int   NOTE_F4 = 65;
	static constexpr int   NOTE_C5 = 72;
	static constexpr int   NOTE_D5 = 74;
	static constexpr int   NOTE_E5 = 76;
	static constexpr int   NOTE_F5 = 77;
	static constexpr int   NOTE_G5 = 79;
	static constexpr int   NOTE_A5 = 81;
	static constexpr int   NOTE_C6 = 84;
	static constexpr int   NOTE_D6 = 86;
	static constexpr int   NOTE_F6 = 89;
	static constexpr int   NOTE_A6 = 93;

	// --- BGM ---
	// 1拍の長さ。1分に 72 拍の、歩くより少し遅いテンポ
	static constexpr float MUSIC_BEAT_SEC = 60.0f / 72.0f;
	static constexpr int   MUSIC_CHORD_COUNT = 4;
	static constexpr int   MUSIC_BEATS_PER_CHORD = 8;
	static constexpr float MUSIC_CHORD_SEC = MUSIC_BEAT_SEC * MUSIC_BEATS_PER_CHORD;
	static constexpr float MUSIC_LOOP_SEC = MUSIC_CHORD_SEC * MUSIC_CHORD_COUNT;

	// パッド：コード1つにつき4音。次のコードと重なるように、ゆっくり立ち上げてゆっくり消す
	static constexpr int   PAD_NOTE_COUNT = 4;
	static constexpr float PAD_ATTACK_SEC = 2.2f;
	static constexpr float PAD_RELEASE_SEC = 2.6f;
	static constexpr float PAD_AMPLITUDE = 0.20f;

	// 同じ高さの音を、この倍率で上と下へわずかにずらして2本重ねる。1本だけより厚く、ゆっくり揺れて聞こえる
	static constexpr float PAD_DETUNE = 1.0025f;
	static constexpr float PAD_OCTAVE_AMPLITUDE = 0.25f;

	// アルペジオ：8分音符（1拍の半分）刻みで、1つのコードにつき 16 個ぶん
	static constexpr int   ARPEGGIO_NOTE_COUNT = 5;
	static constexpr int   ARPEGGIO_STEP_COUNT = MUSIC_BEATS_PER_CHORD * 2;
	static constexpr int   ARPEGGIO_REST = -1;
	static constexpr float ARPEGGIO_STEP_SEC = MUSIC_BEAT_SEC * 0.5f;
	static constexpr float ARPEGGIO_DECAY_SEC = 0.55f;

	// 拍の裏（偶数番目でない音）は少し弱く弾く。全部同じ強さだと機械的に聞こえるため
	static constexpr float ARPEGGIO_OFFBEAT_AMPLITUDE = 0.7f;

	// やまびこの遅れは 8分音符 1.5 個ぶん。拍とずれるので、音数が少なくても動きが出る
	static constexpr float MUSIC_ECHO_DELAY_SEC = ARPEGGIO_STEP_SEC * 1.5f;
	static constexpr float MUSIC_ECHO_FEEDBACK = 0.32f;
};
