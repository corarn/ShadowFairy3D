#include "audio/SoundSynth.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include "game/Random.h"

std::vector<float> SoundSynth::Generate(SoundId id)
{
	switch (id)
	{
	case SoundId::RingHit:			return MakeRingHit();
	case SoundId::BulletHit:		return MakeBulletHit();
	case SoundId::EnemyKilled:		return MakeEnemyKilled();
	case SoundId::PlayerHurt:		return MakePlayerHurt();
	case SoundId::PlayerShot:		return MakePlayerShot();
	case SoundId::EnemyShot:		return MakeEnemyShot();
	case SoundId::AoeStarted:		return MakeAoeStarted();
	case SoundId::AoeExploded:		return MakeAoeExploded();
	case SoundId::StageCleared:		return MakeStageCleared();
	case SoundId::UpgradeChosen:	return MakeUpgradeChosen();
	case SoundId::GameOver:			return MakeGameOver();
	case SoundId::GameCleared:		return MakeGameCleared();
	case SoundId::Lightning:		return MakeLightning();
	case SoundId::Shockwave:		return MakeShockwave();
	case SoundId::CursorMoved:		return MakeCursorMoved();
	case SoundId::BossWindup:		return MakeBossWindup();
	case SoundId::BossSlam:			return MakeBossSlam();
	case SoundId::BossRoar:			return MakeBossRoar();
	case SoundId::BossBreak:		return MakeBossBreak();
	case SoundId::GimmickCleared:	return MakeGimmickCleared();
	case SoundId::ShardCollected:	return MakeShardCollected();
	case SoundId::FusionReady:		return MakeFusionReady();
	case SoundId::FusionStarted:	return MakeFusionStarted();
	case SoundId::FusionEnded:		return MakeFusionEnded();
	case SoundId::Dodged:			return MakeDodged();
	case SoundId::OrbCollected:		return MakeOrbCollected(0);
	case SoundId::OrbCollectedStep1:	return MakeOrbCollected(1);
	case SoundId::OrbCollectedStep2:	return MakeOrbCollected(2);
	case SoundId::OrbCollectedStep3:	return MakeOrbCollected(3);
	case SoundId::LevelUp:			return MakeLevelUp();
	case SoundId::TimingHit:		return MakeTimingHit();
	case SoundId::KillHeavy:		return MakeKillHeavy();
	case SoundId::MultiKill2:		return MakeMultiKill(0);
	case SoundId::MultiKill3:		return MakeMultiKill(1);
	case SoundId::MultiKill4:		return MakeMultiKill(2);
	case SoundId::MultiKill5:		return MakeMultiKill(3);
	case SoundId::TurretFire:		return MakeTurretFire();
	case SoundId::ShellFizzle:		return MakeShellFizzle();
	case SoundId::TimingCharged:	return MakeTimingCharged();
	case SoundId::BossBreakHit:		return MakeBossBreakHit();
	case SoundId::PlayerHurtDouble:	return MakePlayerHurtDouble();
	default:						return std::vector<float>();
	}
}

std::vector<float> SoundSynth::GenerateMusicLoop()
{
	// 先に曲の長さぶんの入れ物を作る。この長さからはみ出した音は、頭へ回り込ませて足す（wrapsAround）。
	// こうすると「終わりの余韻が、次の周の頭に重なって鳴っている」状態がそのまま波形になり、継ぎ目が消える
	std::vector<float> buffer(ToSampleCount(MUSIC_LOOP_SEC), 0.0f);

	// やまびこはアルペジオにだけ掛けたいので、パッドを足す前に掛ける
	AddMusicArpeggio(buffer);
	AddEcho(buffer, MUSIC_ECHO_DELAY_SEC, MUSIC_ECHO_FEEDBACK, true);
	AddMusicPad(buffer);

	FinishLoop(buffer, MUSIC_PEAK);
	return buffer;
}

const char* SoundSynth::GetName(SoundId id)
{
	switch (id)
	{
	case SoundId::RingHit:			return "ring_hit";
	case SoundId::BulletHit:		return "bullet_hit";
	case SoundId::EnemyKilled:		return "enemy_killed";
	case SoundId::PlayerHurt:		return "player_hurt";
	case SoundId::PlayerShot:		return "player_shot";
	case SoundId::EnemyShot:		return "enemy_shot";
	case SoundId::AoeStarted:		return "aoe_started";
	case SoundId::AoeExploded:		return "aoe_exploded";
	case SoundId::StageCleared:		return "stage_cleared";
	case SoundId::UpgradeChosen:	return "upgrade_chosen";
	case SoundId::GameOver:			return "game_over";
	case SoundId::GameCleared:		return "game_cleared";
	case SoundId::Lightning:		return "lightning";
	case SoundId::Shockwave:		return "shockwave";
	case SoundId::CursorMoved:		return "cursor_moved";
	case SoundId::BossWindup:		return "boss_windup";
	case SoundId::BossSlam:			return "boss_slam";
	case SoundId::BossRoar:			return "boss_roar";
	case SoundId::BossBreak:		return "boss_break";
	case SoundId::GimmickCleared:	return "gimmick_cleared";
	case SoundId::ShardCollected:	return "shard_collected";
	case SoundId::FusionReady:		return "fusion_ready";
	case SoundId::FusionStarted:	return "fusion_started";
	case SoundId::FusionEnded:		return "fusion_ended";
	case SoundId::Dodged:			return "dodged";
	case SoundId::OrbCollected:		return "orb_collected";
	case SoundId::OrbCollectedStep1:	return "orb_collected_step1";
	case SoundId::OrbCollectedStep2:	return "orb_collected_step2";
	case SoundId::OrbCollectedStep3:	return "orb_collected_step3";
	case SoundId::LevelUp:			return "level_up";
	case SoundId::TimingHit:		return "timing_hit";
	case SoundId::KillHeavy:		return "kill_heavy";
	case SoundId::MultiKill2:		return "multi_kill_2";
	case SoundId::MultiKill3:		return "multi_kill_3";
	case SoundId::MultiKill4:		return "multi_kill_4";
	case SoundId::MultiKill5:		return "multi_kill_5";
	case SoundId::TurretFire:		return "turret_fire";
	case SoundId::ShellFizzle:		return "shell_fizzle";
	case SoundId::TimingCharged:	return "timing_charged";
	case SoundId::BossBreakHit:		return "boss_break_hit";
	case SoundId::PlayerHurtDouble:	return "player_hurt_double";
	default:						return "unknown";
	}
}

// ---------------------------------------------------------------------------
// 効果音のレシピ
// ---------------------------------------------------------------------------

std::vector<float> SoundSynth::MakeRingHit()
{
	std::vector<float> buffer;

	// 金属の棒をたたくと、基音の 2.76 倍・5.40 倍という「きれいな整数倍ではない」高さがいっしょに鳴る。
	// 整数倍だと笛や弦の音に、こういう半端な倍率だと鐘や金属の音に聞こえる
	static constexpr Partial METAL_BAR[] =
	{
		{ 1.000f, 1.00f, 1.00f },
		{ 2.756f, 0.45f, 0.60f },
		{ 5.404f, 0.18f, 0.35f },
	};
	Tone ring = MakeTone(0.0f, NoteFrequency(NOTE_A6), 1.0f, 0.10f);
	ring.attackSec = 0.0005f;	// たたいた音なので、立ち上がりは雑音が出ないぎりぎりまで速くする
	AddPartials(buffer, ring, METAL_BAR, std::size(METAL_BAR));

	// ほんの少しだけ高さをずらした音を重ねる。2つの波が強め合ったり打ち消し合ったりして、余韻がゆらいで光る
	Tone shimmer = ring;
	shimmer.frequency *= 1.004f;
	shimmer.amplitude = 0.4f;
	AddTone(buffer, shimmer);

	// 当たった瞬間の「カッ」。高い成分だけの、ごく短いノイズ
	Random random(NOISE_SEED);
	Noise strike;
	strike.amplitude = 0.35f;
	strike.decaySec = 0.004f;
	strike.lowpassHz = 9000.0f;
	strike.highpassHz = 3000.0f;
	AddNoise(buffer, strike, random);

	FinishEffect(buffer, RING_HIT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBulletHit()
{
	std::vector<float> buffer;

	// 高さがすばやく下がる短い音。「何かに当たって止まった」感じになる
	Tone tick = MakeTone(0.0f, 720.0f, 1.0f, 0.018f);
	tick.endFrequency = 380.0f;
	tick.glideSec = 0.03f;
	tick.attackSec = 0.001f;
	AddTone(buffer, tick);

	// はじけた質感を足すノイズ。リングの「キン」と聞き分けられるよう、金属っぽい成分は入れない
	Random random(NOISE_SEED);
	Noise puff;
	puff.amplitude = 0.7f;
	puff.decaySec = 0.012f;
	puff.lowpassHz = 5000.0f;
	puff.endLowpassHz = 1500.0f;
	AddNoise(buffer, puff, random);

	FinishEffect(buffer, BULLET_HIT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeEnemyKilled()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 「ポン」。高さが一気に上がる短い音は、水滴や泡がはじける音に聞こえる
	Tone pop = MakeTone(0.0f, 300.0f, 1.0f, 0.045f);
	pop.endFrequency = 760.0f;
	pop.glideSec = 0.05f;
	AddTone(buffer, pop);

	// 低い音を少し足して、体の重さを出す
	Tone body = MakeTone(0.0f, 170.0f, 0.6f, 0.05f);
	body.endFrequency = 95.0f;
	body.glideSec = 0.06f;
	AddTone(buffer, body);

	// 中身が飛び散る、ぬれた音
	Noise splat;
	splat.amplitude = 0.4f;
	splat.decaySec = 0.025f;
	splat.lowpassHz = 2800.0f;
	splat.endLowpassHz = 700.0f;
	AddNoise(buffer, splat, random);

	// 後に続く泡。小さな「ポン」を、高さとタイミングをばらつかせて、だんだん小さく並べる。
	// 1 分に 80 回以上鳴るので、泡は 4 つにして間を詰め、余韻が次の「ポン」と重なって濁らないようにする
	constexpr int BUBBLE_COUNT = 4;
	constexpr float BUBBLE_FIRST_SEC = 0.06f;
	constexpr float BUBBLE_INTERVAL_SEC = 0.04f;
	for (int i = 0; i < BUBBLE_COUNT; i++)
	{
		const float startSec = BUBBLE_FIRST_SEC + BUBBLE_INTERVAL_SEC * static_cast<float>(i) + random.NextRange(0.0f, 0.025f);
		const float frequency = random.NextRange(520.0f, 1250.0f);
		const float fade = 1.0f - 0.7f * static_cast<float>(i) / static_cast<float>(BUBBLE_COUNT);

		Tone bubble = MakeTone(startSec, frequency, 0.32f * fade, 0.016f);
		bubble.endFrequency = frequency * 1.6f;
		bubble.glideSec = 0.03f;
		bubble.attackSec = 0.003f;
		AddTone(buffer, bubble);
	}

	FinishEffect(buffer, ENEMY_KILLED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakePlayerHurt()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// ゲームでいちばん「まずい！」と分かる音にする。3 つの層を重ねる：頭の割れる高い音／腹に響く「ドン」／下がっていく不協和な 2 音
	AddHurtCrack(buffer, 0.0f, 1.0f, random);
	AddHurtBoom(buffer, 80.0f, 40.0f, 1.0f, 0.13f);
	AddHurtFall(buffer, 0.05f, NOTE_D4, 0.25f, 0.45f);

	// 強めにつぶして、平均の大きさ（RMS）を上げる。同じ最大値でも、つぶした音の方が大きく・荒く聞こえる（BossSlam の 2.2 より強く）
	SoftClip(buffer, 3.2f);
	FinishEffect(buffer, PLAYER_HURT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakePlayerHurtDouble()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 2 体とも食らった（HP が 2 回分減る）音。PlayerHurt と同じ部品で、もっと重く・長くする。
	// 割れる音を 2 回続けて「2 回食らった」と分かるようにする。2 回目は少し小さく、間は 1 回目の「パキッ」が消えかけた頃
	constexpr float SECOND_CRACK_SEC = 0.11f;
	AddHurtCrack(buffer, 0.0f, 1.0f, random);
	AddHurtCrack(buffer, SECOND_CRACK_SEC, 0.85f, random);

	// 「ドン」を 2 段。PlayerHurt と同じ 80 → 40Hz に、もう 1 段下（55 → 28Hz）を長く重ねて、腹の底まで響かせる
	AddHurtBoom(buffer, 80.0f, 40.0f, 1.0f, 0.13f);
	AddHurtBoom(buffer, 55.0f, 28.0f, 1.1f, 0.17f);

	// 下がる 2 音は、PlayerHurt より 5 半音低く・長く。2 回目の「パキッ」に合わせて鳴らし始める
	AddHurtFall(buffer, SECOND_CRACK_SEC, NOTE_A3, 0.4f, 0.45f);

	// PlayerHurt（3.2）より少し強くつぶして、長く続く低音まで大きく聞こえるようにする
	SoftClip(buffer, 3.6f);
	FinishEffect(buffer, PLAYER_HURT_DOUBLE_PEAK);
	return buffer;
}

void SoundSynth::AddHurtCrack(std::vector<float>& buffer, float startSec, float amplitude, Random& random)
{
	// ガラスが割れる「パキッ」。高い成分だけのノイズを、すぐ立ち上げて（0.03 秒以内）短く消す
	Noise shatter;
	shatter.startSec = startSec;
	shatter.amplitude = 0.9f * amplitude;
	shatter.attackSec = 0.002f;
	shatter.decaySec = 0.05f;
	shatter.lowpassHz = 13000.0f;
	shatter.highpassHz = 2500.0f;
	AddNoise(buffer, shatter, random);

	// 金属がきしむ「ギャッ」。FM を深く掛けた高い音で、整数倍でない響きのざらつきを出す。揺れは頭だけ強くして、すぐ落ち着かせる
	Tone screech = MakeTone(startSec, 2350.0f, 0.55f * amplitude, 0.06f);
	screech.endFrequency = 1500.0f;
	screech.glideSec = 0.12f;
	screech.attackSec = 0.002f;
	screech.fmRatio = 1.414f;
	screech.fmDepth = 5.0f;
	screech.fmDecaySec = 0.08f;
	AddTone(buffer, screech);

	// 割れた破片の、中くらいの高さの「ザッ」。小さいスピーカーで割れた感じが消えないよう、中音域にも少し置く
	Noise grit;
	grit.startSec = startSec;
	grit.amplitude = 0.5f * amplitude;
	grit.attackSec = 0.002f;
	grit.decaySec = 0.035f;
	grit.lowpassHz = 4500.0f;
	grit.endLowpassHz = 1200.0f;
	grit.highpassHz = 700.0f;
	AddNoise(buffer, grit, random);
}

void SoundSynth::AddHurtBoom(std::vector<float>& buffer, float frequency, float endFrequency, float amplitude, float decaySec)
{
	// 腹に響く低い「ドン」。高さを一気に落とすと、太鼓の皮がゆるむような重い衝撃になる
	Tone boom = MakeTone(0.0f, frequency, amplitude, decaySec);
	boom.endFrequency = endFrequency;
	boom.glideSec = 0.15f;
	boom.attackSec = 0.001f;
	AddTone(buffer, boom);

	// ノート PC の小さいスピーカーは低い音がほとんど出ないので、同じ形を 2 倍・4 倍の高さにも短く重ねて「ドン」を聞こえるようにする
	Tone punch = MakeTone(0.0f, frequency * 2.0f, 0.6f * amplitude, decaySec * 0.5f);
	punch.endFrequency = endFrequency * 2.0f;
	punch.glideSec = 0.1f;
	punch.attackSec = 0.001f;
	AddTone(buffer, punch);

	Tone knock = MakeTone(0.0f, frequency * 4.0f, 0.35f * amplitude, decaySec * 0.3f);
	knock.endFrequency = endFrequency * 3.0f;
	knock.glideSec = 0.06f;
	knock.attackSec = 0.001f;
	AddTone(buffer, knock);
}

void SoundSynth::AddHurtFall(std::vector<float>& buffer, float startSec, int note, float lengthSec, float amplitude)
{
	// 半音だけ違う 2 つの高さを同時に鳴らし、そろって下へ滑らせる。ぶつかり合ってにごるので「痛い・危ない」と感じる。
	// 少しだけ FM を掛けて、ブザーのような荒さを足す
	constexpr float FALL_RATIO = 0.7f;	// 鳴り終わりまでに、高さを 7 割まで下げる（半音 6 つ分くらい）
	for (int i = 0; i < 2; i++)
	{
		Tone tone = MakeTone(startSec, NoteFrequency(note + i), amplitude, 0.0f);
		tone.lengthSec = lengthSec;
		tone.endFrequency = tone.frequency * FALL_RATIO;
		tone.attackSec = 0.004f;
		tone.releaseSec = lengthSec * 0.4f;
		tone.fmRatio = 2.0f;
		tone.fmDepth = 0.8f;
		AddTone(buffer, tone);
	}
}

std::vector<float> SoundSynth::MakePlayerShot()
{
	std::vector<float> buffer;

	// 0.3 秒ごとに鳴り続ける音なので、耳に刺さる高い成分を入れず、立ち上がりも少しゆるめる。
	// FM は鳴り始めだけ軽く掛けて、すぐ弱める。「魔法っぽいきらめき」が一瞬だけ乗る
	Tone bolt = MakeTone(0.0f, NoteFrequency(NOTE_D6), 1.0f, 0.035f);
	bolt.endFrequency = NoteFrequency(NOTE_G5);
	bolt.glideSec = 0.08f;
	bolt.attackSec = 0.006f;
	bolt.fmRatio = 2.0f;
	bolt.fmDepth = 0.5f;
	bolt.fmDecaySec = 0.03f;
	AddTone(buffer, bolt);

	// 1オクターブ下を重ねて、細い音にならないようにする
	Tone warmth = MakeTone(0.0f, NoteFrequency(NOTE_D5), 0.4f, 0.04f);
	warmth.endFrequency = NoteFrequency(NOTE_G5) * 0.5f;
	warmth.glideSec = 0.08f;
	warmth.attackSec = 0.006f;
	AddTone(buffer, warmth);

	// 息のような、かすかな空気の音
	Random random(NOISE_SEED);
	Noise breath;
	breath.amplitude = 0.08f;
	breath.attackSec = 0.005f;
	breath.decaySec = 0.025f;
	breath.lowpassHz = 4000.0f;
	breath.highpassHz = 1500.0f;
	AddNoise(buffer, breath, random);

	FinishEffect(buffer, PLAYER_SHOT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeEnemyShot()
{
	std::vector<float> buffer;

	// プレイヤーの弾より1オクターブ以上低くする。FM の倍率を半端な数にすると、にごった敵らしい音になる
	Tone growl = MakeTone(0.0f, NoteFrequency(NOTE_BB3) * 2.0f, 1.0f, 0.05f);
	growl.endFrequency = NoteFrequency(NOTE_BB3);
	growl.glideSec = 0.1f;
	growl.attackSec = 0.004f;
	growl.fmRatio = 1.41f;
	growl.fmDepth = 2.0f;
	growl.fmDecaySec = 0.04f;
	AddTone(buffer, growl);

	Random random(NOISE_SEED);
	Noise spit;
	spit.amplitude = 0.2f;
	spit.decaySec = 0.03f;
	spit.lowpassHz = 3000.0f;
	spit.endLowpassHz = 800.0f;
	AddNoise(buffer, spit, random);

	FinishEffect(buffer, ENEMY_SHOT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeAoeStarted()
{
	std::vector<float> buffer;

	// 1オクターブ上まで滑らかに上がる音。爆発（1秒後）より前に鳴り終わるよう、短くしてある。
	// 敵の数だけ何度も鳴るので、ゆっくり立ち上げて、耳につかないようにする
	Tone rise;
	rise.lengthSec = 0.36f;
	rise.frequency = NoteFrequency(NOTE_A4);
	rise.endFrequency = NoteFrequency(NOTE_A5);
	rise.attackSec = 0.07f;
	rise.releaseSec = 0.14f;
	rise.fmRatio = 2.0f;
	rise.fmDepth = 0.35f;
	AddTone(buffer, rise);

	// 少し高さをずらした音を重ねると、音量が「ワンワン」と波打つ（うなり）。
	// 高さが上がるほど波打ちが速くなるので、「迫ってくる」感じが出る
	Tone beat = rise;
	beat.frequency *= 1.012f;
	beat.endFrequency *= 1.012f;
	beat.amplitude = 0.7f;
	AddTone(buffer, beat);

	FinishEffect(buffer, AOE_STARTED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeAoeExploded()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 爆発の本体。最初は明るく、だんだんこもっていくノイズ（遠ざかる爆風のように聞こえる）
	Noise blast;
	blast.decaySec = 0.11f;
	blast.lowpassHz = 4500.0f;
	blast.endLowpassHz = 160.0f;
	AddNoise(buffer, blast, random);

	// 最初の一瞬だけの、鋭い「パン」
	Noise crack;
	crack.amplitude = 0.5f;
	crack.decaySec = 0.01f;
	crack.lowpassHz = 9000.0f;
	crack.highpassHz = 1800.0f;
	AddNoise(buffer, crack, random);

	// おなかに響く低音
	Tone boom = MakeTone(0.0f, 150.0f, 0.9f, 0.13f);
	boom.endFrequency = 50.0f;
	boom.glideSec = 0.14f;
	boom.attackSec = 0.001f;
	AddTone(buffer, boom);

	SoftClip(buffer, 2.0f);
	FinishEffect(buffer, AOE_EXPLODED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeLightning()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 落ちた瞬間の「バリッ」。高い成分だけの鋭いノイズ
	Noise crack;
	crack.amplitude = 0.9f;
	crack.decaySec = 0.022f;
	crack.lowpassHz = 11000.0f;
	crack.highpassHz = 2200.0f;
	AddNoise(buffer, crack, random);

	// 少し遅れてもう一度、小さく。稲妻が枝分かれして2回光ったように聞こえる
	Noise secondCrack = crack;
	secondCrack.startSec = 0.045f;
	secondCrack.amplitude = 0.45f;
	secondCrack.decaySec = 0.03f;
	AddNoise(buffer, secondCrack, random);

	// 後に残る、こもっていく「ゴロ…」
	Noise rumble;
	rumble.amplitude = 0.6f;
	rumble.decaySec = 0.16f;
	rumble.lowpassHz = 1800.0f;
	rumble.endLowpassHz = 140.0f;
	AddNoise(buffer, rumble, random);

	// 電気らしい「ジッ」という響き。高さが一気に下がる、にごった音
	Tone zap = MakeTone(0.0f, 1900.0f, 0.35f, 0.035f);
	zap.endFrequency = 240.0f;
	zap.glideSec = 0.07f;
	zap.attackSec = 0.001f;
	zap.fmRatio = 3.37f;
	zap.fmDepth = 2.5f;
	AddTone(buffer, zap);

	SoftClip(buffer, 1.6f);
	FinishEffect(buffer, LIGHTNING_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeShockwave()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 低い「ドン」。敵の爆発（もっと高くて荒い音）と聞き分けられるよう、ノイズは控えめにして低音を主役にする
	Tone thump = MakeTone(0.0f, 190.0f, 1.0f, 0.10f);
	thump.endFrequency = 62.0f;
	thump.glideSec = 0.11f;
	thump.attackSec = 0.001f;
	AddTone(buffer, thump);

	// 外へ広がっていく風。こもった所から始めて、少しだけ明るくしてから消す
	Noise whoosh;
	whoosh.amplitude = 0.35f;
	whoosh.attackSec = 0.02f;
	whoosh.decaySec = 0.09f;
	whoosh.lowpassHz = 700.0f;
	whoosh.endLowpassHz = 2600.0f;
	AddNoise(buffer, whoosh, random);

	// リングの強化だと分かるよう、リングと同じ高さの金属の響きをうっすら重ねる
	Tone ring = MakeTone(0.0f, NoteFrequency(NOTE_A5), 0.16f, 0.12f);
	ring.attackSec = 0.001f;
	AddTone(buffer, ring);

	FinishEffect(buffer, SHOCKWAVE_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeCursorMoved()
{
	std::vector<float> buffer;

	// 木をたたいたような、ごく短い「コッ」。何度も鳴らすので、小さく、余韻を残さない
	Tone tick = MakeTone(0.0f, NoteFrequency(NOTE_D6), 1.0f, 0.016f);
	tick.endFrequency = NoteFrequency(NOTE_A5);
	tick.glideSec = 0.02f;
	tick.attackSec = 0.001f;
	AddTone(buffer, tick);

	FinishEffect(buffer, CURSOR_MOVED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBossWindup()
{
	std::vector<float> buffer;

	// 低い所から、うなりながら上がっていく。「何か来る」と気づかせる合図で、攻撃のたびに鳴るので小さくしてある
	Tone growl;
	growl.lengthSec = 0.42f;
	growl.frequency = NoteFrequency(NOTE_A2);
	growl.endFrequency = NoteFrequency(NOTE_E3);
	growl.attackSec = 0.05f;
	growl.releaseSec = 0.16f;
	growl.fmRatio = 0.5f;
	growl.fmDepth = 1.8f;
	AddTone(buffer, growl);

	// 少し高さをずらした音を重ねて、のどを鳴らすような「グルル」という波打ちを作る
	Tone rattle = growl;
	rattle.frequency *= 1.03f;
	rattle.endFrequency *= 1.03f;
	rattle.amplitude = 0.8f;
	AddTone(buffer, rattle);

	FinishEffect(buffer, BOSS_WINDUP_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBossSlam()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 地面に響く低音。敵の小さな爆発よりずっと低く、長く残す
	Tone thud = MakeTone(0.0f, 110.0f, 1.0f, 0.22f);
	thud.endFrequency = 38.0f;
	thud.glideSec = 0.2f;
	thud.attackSec = 0.001f;
	AddTone(buffer, thud);

	// 砕けた石が飛び散るような、こもっていくノイズ
	Noise debris;
	debris.amplitude = 0.8f;
	debris.decaySec = 0.16f;
	debris.lowpassHz = 3200.0f;
	debris.endLowpassHz = 120.0f;
	AddNoise(buffer, debris, random);

	// 当たった瞬間の「ガッ」
	Noise crack;
	crack.amplitude = 0.5f;
	crack.decaySec = 0.012f;
	crack.lowpassHz = 7000.0f;
	crack.highpassHz = 1200.0f;
	AddNoise(buffer, crack, random);

	SoftClip(buffer, 2.2f);
	FinishEffect(buffer, BOSS_SLAM_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBossRoar()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// ネズミなので、低い声ではなく「高い所から下がっていく、にごった声」にする。FM を深く掛けて、ざらついた声にする
	Tone voice;
	voice.lengthSec = 0.9f;
	voice.frequency = 520.0f;
	voice.endFrequency = 170.0f;
	voice.attackSec = 0.04f;
	voice.releaseSec = 0.3f;
	voice.fmRatio = 0.53f;
	voice.fmDepth = 3.2f;
	AddTone(buffer, voice);

	// 1オクターブ下を重ねて、体の大きさを感じさせる
	Tone chest = voice;
	chest.frequency *= 0.5f;
	chest.endFrequency *= 0.5f;
	chest.amplitude = 0.8f;
	chest.fmRatio = 1.47f;
	AddTone(buffer, chest);

	// 息の音
	Noise breath;
	breath.amplitude = 0.35f;
	breath.attackSec = 0.05f;
	breath.decaySec = 0.22f;
	breath.lowpassHz = 2400.0f;
	breath.endLowpassHz = 500.0f;
	AddNoise(buffer, breath, random);

	SoftClip(buffer, 1.8f);
	FinishEffect(buffer, BOSS_ROAR_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBossBreak()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// ガラスが割れるような、高い成分だけのノイズ
	Noise shatter;
	shatter.amplitude = 0.7f;
	shatter.decaySec = 0.07f;
	shatter.lowpassHz = 12000.0f;
	shatter.highpassHz = 3500.0f;
	AddNoise(buffer, shatter, random);

	// 明るい和音を、下から順に。「やった」と分かる音にする
	static constexpr int NOTES[] = { NOTE_D5, NOTE_A5, NOTE_D6, NOTE_F6 };
	constexpr float NOTE_INTERVAL_SEC = 0.06f;
	for (int i = 0; i < static_cast<int>(std::size(NOTES)); i++)
	{
		AddChime(buffer, 0.03f + NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(NOTES[i]), 0.9f, 0.22f);
	}

	AddEcho(buffer, 0.16f, 0.3f, false);
	FinishEffect(buffer, BOSS_BREAK_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeGimmickCleared()
{
	std::vector<float> buffer;

	// ド → 上のソ の2音。短くて明るい「ピロン」
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_C6), 0.8f, 0.10f);
	AddChime(buffer, 0.08f, NoteFrequency(NOTE_G5) * 2.0f, 1.0f, 0.16f);

	FinishEffect(buffer, GIMMICK_CLEARED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeShardCollected()
{
	std::vector<float> buffer;

	// 高くて短い「チリン」。続けて何個も拾うので、小さく、余韻を短くしてある
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_A6), 1.0f, 0.07f);
	AddChime(buffer, 0.045f, NoteFrequency(NOTE_A6) * 1.5f, 0.6f, 0.06f);

	FinishEffect(buffer, SHARD_COLLECTED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeOrbCollected(int step)
{
	std::vector<float> buffer;

	// 小さく短い「ポロン」（ド → ミの 2 音）。かけらの「チリン」（ラ）より低く、やわらかい。
	// 続けて拾った段だけ、2 音とも全音ずつ高くする（拾い続けると、音が階段のように上がっていく）
	const int shift = step * ORB_PITCH_SEMITONES_PER_STEP;
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_C6 + shift), 0.9f, 0.05f);
	AddChime(buffer, 0.035f, NoteFrequency(NOTE_C6 + 4 + shift), 0.7f, 0.06f);

	FinishEffect(buffer, ORB_COLLECTED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeLevelUp()
{
	std::vector<float> buffer;

	// ド・ミ・ソ・ド・ミ と速く駆け上がり、最後の音を長く伸ばす（ステージクリアの 4 音より高く・速く・1 音多い）
	static constexpr int NOTES[] = { NOTE_C5, NOTE_C5 + 4, NOTE_G5, NOTE_C6, NOTE_C6 + 4 };
	constexpr int NOTE_COUNT = static_cast<int>(std::size(NOTES));
	constexpr float NOTE_INTERVAL_SEC = 0.06f;
	for (int i = 0; i < NOTE_COUNT; i++)
	{
		const bool isLast = (i == NOTE_COUNT - 1);
		AddChime(buffer, NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(NOTES[i]), isLast ? 1.0f : 0.75f, isLast ? 0.30f : 0.12f);
	}
	// 最後の音の上に、小さなきらめきを 2 つ
	AddChime(buffer, NOTE_INTERVAL_SEC * static_cast<float>(NOTE_COUNT) + 0.04f, NoteFrequency(NOTE_C6 + 4) * 2.0f, 0.35f, 0.08f);
	AddChime(buffer, NOTE_INTERVAL_SEC * static_cast<float>(NOTE_COUNT) + 0.10f, NoteFrequency(NOTE_G5) * 4.0f, 0.25f, 0.08f);

	AddEcho(buffer, 0.15f, 0.25f, false);
	FinishEffect(buffer, LEVEL_UP_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeTimingHit()
{
	std::vector<float> buffer;

	// リングの命中と同じ「金属の棒」の鳴り方（整数倍でない倍音）を高めに短く鳴らし、
	// すぐ後に澄んだ高い音を重ねて「決まった！」と上がって聞こえるようにする
	static constexpr Partial METAL_BAR[] =
	{
		{ 1.000f, 1.00f, 1.00f },
		{ 2.756f, 0.40f, 0.55f },
		{ 5.404f, 0.15f, 0.30f },
	};
	Tone strike = MakeTone(0.0f, NoteFrequency(NOTE_E5) * 2.0f, 1.0f, 0.06f);
	strike.attackSec = 0.0005f;
	AddPartials(buffer, strike, METAL_BAR, std::size(METAL_BAR));
	AddChime(buffer, 0.03f, NoteFrequency(NOTE_A6) * 1.5f, 0.55f, 0.09f);

	FinishEffect(buffer, TIMING_HIT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeKillHeavy()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 低く重い「ドゥン」。小さい敵の「ポン」（高さが上がる）とは逆に、高さを一気に落として重さを出す。
	// 倒した後の短いスローに合うよう、低音を 0.3 秒ほど残す（decay 0.1 秒 × 約 3 で、まだ聞こえる大きさ）
	Tone thud = MakeTone(0.0f, 150.0f, 1.0f, 0.10f);
	thud.endFrequency = 46.0f;
	thud.glideSec = 0.12f;
	thud.attackSec = 0.001f;
	AddTone(buffer, thud);

	// ノート PC の小さいスピーカーでも重さが分かるよう、同じ形を 1 オクターブ上にも重ねる（PlayerHurt と同じ考え方）
	Tone knock = MakeTone(0.0f, 300.0f, 0.5f, 0.04f);
	knock.endFrequency = 110.0f;
	knock.glideSec = 0.06f;
	knock.attackSec = 0.001f;
	AddTone(buffer, knock);

	// よろいが割れる、高い成分だけの鋭いノイズ
	Noise crack;
	crack.amplitude = 0.55f;
	crack.decaySec = 0.025f;
	crack.lowpassHz = 11000.0f;
	crack.highpassHz = 3000.0f;
	AddNoise(buffer, crack, random);

	// 割れた破片の、短い金属の響き。整数倍でない高さを重ねて「カシャン」にする。
	// 敵の攻撃ではないので明るくてよいが、リングの「キン」と混ざらないよう短く切る
	static constexpr Partial SHARD[] =
	{
		{ 1.000f, 1.00f, 1.00f },
		{ 2.317f, 0.60f, 0.70f },
		{ 3.891f, 0.35f, 0.45f },
	};
	Tone shard = MakeTone(0.008f, 1650.0f, 0.22f, 0.03f);
	shard.attackSec = 0.0005f;
	AddPartials(buffer, shard, SHARD, std::size(SHARD));

	// 砕けた中身が落ちる、こもっていくノイズ。低音の余韻に厚みを足す
	Noise debris;
	debris.amplitude = 0.4f;
	debris.decaySec = 0.06f;
	debris.lowpassHz = 2400.0f;
	debris.endLowpassHz = 150.0f;
	AddNoise(buffer, debris, random);

	SoftClip(buffer, 1.8f);
	FinishEffect(buffer, KILL_HEAVY_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeMultiKill(int step)
{
	std::vector<float> buffer;

	// 段ごとの高さ。ラ → 上のレ → ファ → ラ と、BGM と同じニ短調の和音（レ・ファ・ラ）の音だけで 1 段ずつ上がる。
	// 和音の仲間どうしなので、2 体目の音が鳴っている所に 3 体目の音が重なっても濁らない
	static constexpr int NOTES[MULTI_KILL_STEP_COUNT] = { NOTE_A5, NOTE_D6, NOTE_F6, NOTE_A6 };
	const int clampedStep = std::clamp(step, 0, MULTI_KILL_STEP_COUNT - 1);
	const float level = static_cast<float>(clampedStep);
	const float frequency = NoteFrequency(NOTES[clampedStep]);

	// リングの命中と同じ「金属の棒」の鳴り方（整数倍でない倍音）。段が上がるほど上の倍音を強く・長く残して、明るくする
	const float brightness = 1.0f + 0.25f * level;
	const Partial metalBar[] =
	{
		{ 1.000f, 1.00f, 1.00f },
		{ 2.756f, 0.30f * brightness, 0.55f },
		{ 5.404f, 0.10f * brightness, 0.30f + 0.05f * level },
	};

	// 段が上がるほど、少しずつ長く伸ばす
	Tone strike = MakeTone(0.0f, frequency, 1.0f, 0.055f + 0.01f * level);
	strike.attackSec = 0.0005f;
	AddPartials(buffer, strike, metalBar, std::size(metalBar));

	// ほんの少しだけ高さをずらした音を重ねて、余韻をゆらして光らせる（RingHit と同じ方法）
	Tone shimmer = strike;
	shimmer.frequency *= 1.004f;
	shimmer.amplitude = 0.3f;
	AddTone(buffer, shimmer);

	// 4 体目からは 1 オクターブ上のきらめきを、5 体目はさらにもう 1 つ（上の和音の音）を、少し遅らせて足す。いちばん華やかにする
	if (clampedStep >= 2)
	{
		AddChime(buffer, 0.035f, frequency * 2.0f, 0.30f, 0.05f);
	}
	if (clampedStep >= 3)
	{
		AddChime(buffer, 0.07f, NoteFrequency(NOTE_D6) * 4.0f, 0.22f, 0.05f);
	}

	FinishEffect(buffer, MULTI_KILL_PEAK + MULTI_KILL_PEAK_PER_STEP * level);
	return buffer;
}

std::vector<float> SoundSynth::MakeTurretFire()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 筒から玉が飛び出す「ポン」。栓を抜いたように、高さが少し上がってからすぐ消える。
	// 敵の攻撃なので、FM の倍率を半端な数にして、にごった暗い音色にする（敵の弾の音と同じ考え方）
	Tone pop = MakeTone(0.0f, 140.0f, 1.0f, 0.045f);
	pop.endFrequency = 200.0f;
	pop.glideSec = 0.025f;
	pop.attackSec = 0.002f;
	pop.fmRatio = 0.71f;
	pop.fmDepth = 1.2f;
	pop.fmDecaySec = 0.03f;
	AddTone(buffer, pop);

	// 筒の中で空気がはじける、こもった短いノイズ
	Noise burst;
	burst.amplitude = 0.5f;
	burst.decaySec = 0.015f;
	burst.lowpassHz = 1400.0f;
	burst.endLowpassHz = 500.0f;
	AddNoise(buffer, burst, random);

	// 玉が飛んでいく短い風切り。こもった所から少しだけ明るくして消す（明るくしすぎると味方の音に聞こえるので、上は 1800Hz まで）
	Noise whoosh;
	whoosh.startSec = 0.02f;
	whoosh.amplitude = 0.28f;
	whoosh.attackSec = 0.03f;
	whoosh.decaySec = 0.045f;
	whoosh.lowpassHz = 900.0f;
	whoosh.endLowpassHz = 1800.0f;
	whoosh.highpassHz = 400.0f;
	AddNoise(buffer, whoosh, random);

	FinishEffect(buffer, TURRET_FIRE_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeShellFizzle()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 空気が抜ける「シュ…」。少し明るい所から始めて、こもっていくノイズ。立ち上がりをゆるめて、爆発や命中の音と区別する
	Noise hiss;
	hiss.amplitude = 0.6f;
	hiss.attackSec = 0.012f;
	hiss.decaySec = 0.04f;
	hiss.lowpassHz = 5000.0f;
	hiss.endLowpassHz = 900.0f;
	hiss.highpassHz = 700.0f;
	AddNoise(buffer, hiss, random);

	// しぼむ感じを出す、高さが下がっていく小さな音（風船の空気が抜けるように）
	Tone deflate = MakeTone(0.0f, 620.0f, 0.35f, 0.035f);
	deflate.endFrequency = 240.0f;
	deflate.glideSec = 0.12f;
	deflate.attackSec = 0.008f;
	AddTone(buffer, deflate);

	FinishEffect(buffer, SHELL_FIZZLE_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeTimingCharged()
{
	std::vector<float> buffer;

	// 上のレ → ラ と、5 度上がる小さな 2 音の「キラン」。上がる音は「戻った・使える」と聞こえる。
	// BGM と同じ和音の音なので、ほかの音と重なっても濁らない。目は猫とリングを見ているので、耳だけで気づければよい
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_D6), 0.7f, 0.04f);
	AddChime(buffer, 0.055f, NoteFrequency(NOTE_A6), 1.0f, 0.06f);

	FinishEffect(buffer, TIMING_CHARGED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeBossBreakHit()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 深い「ズドン」。ボスの着地（BossSlam、110→38Hz）よりさらに低い所から落として、いちばん重い一撃にする。
	// 長いスロー（0.45 秒）の間ずっと低音が残るよう、消える速さをゆっくりにする
	Tone boom = MakeTone(0.0f, 95.0f, 1.0f, 0.18f);
	boom.endFrequency = 34.0f;
	boom.glideSec = 0.3f;
	boom.attackSec = 0.001f;
	AddTone(buffer, boom);

	// ノート PC の小さいスピーカーでも「ズドン」が聞こえるよう、1 オクターブ上にも短く重ねる
	Tone punch = MakeTone(0.0f, 220.0f, 0.55f, 0.05f);
	punch.endFrequency = 75.0f;
	punch.glideSec = 0.08f;
	punch.attackSec = 0.001f;
	AddTone(buffer, punch);

	// 当たった瞬間の「ガッ」。高い所は BossBreak のガラスの音が受け持つので、こちらは中くらいの高さまでにする
	Noise impact;
	impact.amplitude = 0.6f;
	impact.decaySec = 0.02f;
	impact.lowpassHz = 3500.0f;
	impact.highpassHz = 600.0f;
	AddNoise(buffer, impact, random);

	// 地面と空気がふるえる、こもっていく長いとどろき
	Noise rumble;
	rumble.amplitude = 0.45f;
	rumble.attackSec = 0.01f;
	rumble.decaySec = 0.14f;
	rumble.lowpassHz = 1200.0f;
	rumble.endLowpassHz = 90.0f;
	AddNoise(buffer, rumble, random);

	SoftClip(buffer, 2.2f);
	FinishEffect(buffer, BOSS_BREAK_HIT_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeFusionReady()
{
	std::vector<float> buffer;

	// ファ・ラ・上のレ と上がっていく3音。「準備ができた」と知らせる
	static constexpr int NOTES[] = { NOTE_F5, NOTE_A5, NOTE_D6 };
	constexpr float NOTE_INTERVAL_SEC = 0.08f;
	for (int i = 0; i < static_cast<int>(std::size(NOTES)); i++)
	{
		AddChime(buffer, NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(NOTES[i]), 0.9f, 0.16f);
	}

	AddEcho(buffer, 0.15f, 0.25f, false);
	FinishEffect(buffer, FUSION_READY_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeFusionStarted()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 下から一気に駆け上がる音（2オクターブ）。力がたまって、はじける感じにする
	constexpr float RISE_SEC = 0.32f;
	Tone rise;
	rise.lengthSec = RISE_SEC;
	rise.frequency = NoteFrequency(NOTE_D4);
	rise.endFrequency = NoteFrequency(NOTE_D6);
	rise.attackSec = 0.03f;
	rise.releaseSec = 0.06f;
	rise.fmRatio = 2.0f;
	rise.fmDepth = 0.8f;
	rise.amplitude = 0.7f;
	AddTone(buffer, rise);

	// 駆け上がりに重ねる、だんだん明るくなる風の音
	Noise swell;
	swell.amplitude = 0.3f;
	swell.attackSec = 0.2f;
	swell.decaySec = 0.12f;
	swell.lowpassHz = 800.0f;
	swell.endLowpassHz = 6000.0f;
	AddNoise(buffer, swell, random);

	// 上りきった所で、明るい和音（レ・ファ・ラ・上のレ）をいっせいに鳴らす
	static constexpr int CHORD[] = { NOTE_D5, NOTE_F5, NOTE_A5, NOTE_D6, NOTE_F6 };
	for (int i = 0; i < static_cast<int>(std::size(CHORD)); i++)
	{
		AddChime(buffer, RISE_SEC + 0.012f * static_cast<float>(i), NoteFrequency(CHORD[i]), 0.9f, 0.34f);
	}

	// はじけた瞬間の、おなかに響く低音
	Tone boom = MakeTone(RISE_SEC, 120.0f, 0.8f, 0.16f);
	boom.endFrequency = 48.0f;
	boom.glideSec = 0.16f;
	boom.attackSec = 0.001f;
	AddTone(buffer, boom);

	AddEcho(buffer, 0.19f, 0.32f, false);
	FinishEffect(buffer, FUSION_STARTED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeFusionEnded()
{
	std::vector<float> buffer;

	// 上のレ → ラ と下がる2音。「元に戻った」と分かる、やわらかい音
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_D6), 0.8f, 0.12f);
	AddChime(buffer, 0.1f, NoteFrequency(NOTE_A5), 0.9f, 0.2f);

	FinishEffect(buffer, FUSION_ENDED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeDodged()
{
	std::vector<float> buffer;
	Random random(NOISE_SEED);

	// 風を切る「シュッ」。こもった所から一気に明るくなるノイズ
	Noise swish;
	swish.amplitude = 0.55f;
	swish.attackSec = 0.015f;
	swish.decaySec = 0.045f;
	swish.lowpassHz = 900.0f;
	swish.endLowpassHz = 7000.0f;
	swish.highpassHz = 500.0f;
	AddNoise(buffer, swish, random);

	// 続けて、小さなきらめき（高い2音）。「うまくよけた」と分かる、明るい音にする
	AddChime(buffer, 0.05f, NoteFrequency(NOTE_C6), 0.6f, 0.07f);
	AddChime(buffer, 0.10f, NoteFrequency(NOTE_F6), 0.8f, 0.10f);

	FinishEffect(buffer, DODGED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeStageCleared()
{
	std::vector<float> buffer;

	// ファ・ラ・ド・ファ（明るい和音）を下から順に。BGM と同じ調の仲間なので、重なっても濁らない
	static constexpr int NOTES[] = { NOTE_F5, NOTE_A5, NOTE_C6, NOTE_F6 };
	constexpr int NOTE_COUNT = static_cast<int>(std::size(NOTES));
	constexpr float NOTE_INTERVAL_SEC = 0.09f;
	for (int i = 0; i < NOTE_COUNT; i++)
	{
		// 最後の1音だけ大きく、長く伸ばして「着いた」感じにする
		const bool isLast = (i == NOTE_COUNT - 1);
		AddChime(buffer, NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(NOTES[i]), isLast ? 1.0f : 0.8f, isLast ? 0.24f : 0.15f);
	}

	AddEcho(buffer, 0.18f, 0.3f, false);
	FinishEffect(buffer, STAGE_CLEARED_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeUpgradeChosen()
{
	std::vector<float> buffer;

	// ラ → 上のレ の2音。低い音から高い音へ上がると、「決まった・良くなった」と聞こえる
	constexpr float SECOND_NOTE_SEC = 0.13f;
	const float secondFrequency = NoteFrequency(NOTE_D6);
	AddChime(buffer, 0.0f, NoteFrequency(NOTE_A5), 0.8f, 0.22f);
	AddChime(buffer, SECOND_NOTE_SEC, secondFrequency, 1.0f, 0.28f);

	// 2音目にだけ、少し高さをずらした音を重ねて余韻を揺らす
	AddTone(buffer, MakeTone(SECOND_NOTE_SEC, secondFrequency * 1.003f, 0.3f, 0.28f));

	AddEcho(buffer, 0.21f, 0.28f, false);
	FinishEffect(buffer, UPGRADE_CHOSEN_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeGameOver()
{
	std::vector<float> buffer;

	// レ・ラ・ファ・レ（暗い和音）を上から順に下がる。1オクターブ下（0.5 倍）も混ぜて、重く暗い音色にする
	static constexpr int NOTES[] = { NOTE_D4, NOTE_A3, NOTE_F3, NOTE_D3 };
	static constexpr Partial DARK[] =
	{
		{ 1.0f, 1.00f, 1.0f },
		{ 2.0f, 0.40f, 0.7f },
		{ 3.0f, 0.18f, 0.5f },
		{ 0.5f, 0.45f, 1.0f },
	};
	constexpr int NOTE_COUNT = static_cast<int>(std::size(NOTES));
	constexpr float NOTE_INTERVAL_SEC = 0.36f;

	// 半音1つぶん低い高さの倍率（2 の 12 乗根の逆数）
	constexpr float SEMITONE_DOWN = 0.9439f;

	for (int i = 0; i < NOTE_COUNT; i++)
	{
		const bool isLast = (i == NOTE_COUNT - 1);
		Tone note = MakeTone(NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(NOTES[i]), 1.0f, isLast ? 0.30f : 0.20f);
		note.attackSec = 0.015f;
		if (isLast)
		{
			// 最後の音は、鳴りながら半音ぶん沈んでいく。力が抜けて終わる感じになる
			note.endFrequency = note.frequency * SEMITONE_DOWN;
			note.glideSec = 0.9f;
		}
		AddPartials(buffer, note, DARK, std::size(DARK));

		// 少し低くずらした音を重ねて、にごった厚みを出す
		Tone detuned = note;
		detuned.frequency *= 0.992f;
		detuned.endFrequency *= 0.992f;
		detuned.amplitude = 0.5f;
		AddTone(buffer, detuned);
	}

	// 全体の下に流す、低くこもった風のようなノイズ
	Random random(NOISE_SEED);
	Noise wind;
	wind.amplitude = 0.12f;
	wind.attackSec = 0.3f;
	wind.decaySec = 0.4f;
	wind.lowpassHz = 500.0f;
	wind.endLowpassHz = 150.0f;
	AddNoise(buffer, wind, random);

	FinishEffect(buffer, GAME_OVER_PEAK);
	return buffer;
}

std::vector<float> SoundSynth::MakeGameCleared()
{
	std::vector<float> buffer;

	// 整数倍の倍音をたくさん重ねると、ラッパのような張りのある音になる
	static constexpr Partial BRASS[] =
	{
		{ 1.0f, 1.00f, 1.0f },
		{ 2.0f, 0.55f, 0.9f },
		{ 3.0f, 0.35f, 0.8f },
		{ 4.0f, 0.20f, 0.7f },
		{ 5.0f, 0.10f, 0.6f },
	};

	// 「タ・タ・タ・ターン」。短い3音で駆け上がって、4音目を長く伸ばす
	static constexpr int MELODY[] = { NOTE_C5, NOTE_F5, NOTE_A5, NOTE_C6 };
	constexpr int MELODY_COUNT = static_cast<int>(std::size(MELODY));
	constexpr float NOTE_INTERVAL_SEC = 0.14f;
	constexpr float SHORT_DECAY_SEC = 0.07f;
	constexpr float LONG_DECAY_SEC = 0.30f;
	constexpr float BRASS_ATTACK_SEC = 0.012f;
	const float lastNoteSec = NOTE_INTERVAL_SEC * static_cast<float>(MELODY_COUNT - 1);

	for (int i = 0; i < MELODY_COUNT; i++)
	{
		const bool isLast = (i == MELODY_COUNT - 1);
		Tone note = MakeTone(NOTE_INTERVAL_SEC * static_cast<float>(i), NoteFrequency(MELODY[i]), 1.0f, isLast ? LONG_DECAY_SEC : SHORT_DECAY_SEC);
		note.attackSec = BRASS_ATTACK_SEC;
		AddPartials(buffer, note, BRASS, std::size(BRASS));
	}

	// 伸ばす音の下に和音（ファ・ラ・ド）を敷いて、1本の旋律を「みんなで鳴らした」厚みにする
	static constexpr int CHORD[] = { NOTE_F4, NOTE_A4, NOTE_C5 };
	for (const int chordNote : CHORD)
	{
		Tone support = MakeTone(lastNoteSec, NoteFrequency(chordNote), 0.35f, LONG_DECAY_SEC);
		support.attackSec = BRASS_ATTACK_SEC;
		AddPartials(buffer, support, BRASS, std::size(BRASS));
	}

	// 少し遅れて、高い所で鳴るきらめき
	AddChime(buffer, lastNoteSec + NOTE_INTERVAL_SEC, NoteFrequency(NOTE_F6), 0.25f, 0.25f);

	AddEcho(buffer, 0.16f, 0.25f, false);
	FinishEffect(buffer, GAME_CLEARED_PEAK);
	return buffer;
}

// ---------------------------------------------------------------------------
// BGM
// ---------------------------------------------------------------------------

void SoundSynth::AddMusicPad(std::vector<float>& buffer)
{
	// ニ短調（レが中心の、暗めで落ち着いた調）。4つ目だけ落ち着ききらない響きにしてあるので、頭へ戻りたくなる
	static constexpr int PAD_NOTES[MUSIC_CHORD_COUNT][PAD_NOTE_COUNT] =
	{
		{ NOTE_D3,  NOTE_A3, NOTE_D4,  NOTE_F4 },	// Dm
		{ NOTE_BB2, NOTE_F3, NOTE_A3,  NOTE_D4 },	// B♭maj7
		{ NOTE_G2,  NOTE_D3, NOTE_BB3, NOTE_F4 },	// Gm7
		{ NOTE_A2,  NOTE_E3, NOTE_A3,  NOTE_D4 },	// Asus4
	};

	for (int chord = 0; chord < MUSIC_CHORD_COUNT; chord++)
	{
		for (const int note : PAD_NOTES[chord])
		{
			// 消え始めるのは、次のコードが立ち上がり始めるのと同じ時刻。前後が重なって、切れ目なく入れ替わる
			Tone pad;
			pad.startSec = MUSIC_CHORD_SEC * static_cast<float>(chord);
			pad.lengthSec = MUSIC_CHORD_SEC + PAD_RELEASE_SEC;
			pad.attackSec = PAD_ATTACK_SEC;
			pad.releaseSec = PAD_RELEASE_SEC;
			pad.amplitude = PAD_AMPLITUDE;
			pad.wrapsAround = true;

			const float frequency = NoteFrequency(note);
			pad.frequency = frequency * PAD_DETUNE;
			AddTone(buffer, pad);
			pad.frequency = frequency / PAD_DETUNE;
			AddTone(buffer, pad);

			// 1オクターブ上をうっすら足す。サイン波だけだと、こもって聞こえるため
			pad.frequency = frequency * 2.0f;
			pad.amplitude = PAD_AMPLITUDE * PAD_OCTAVE_AMPLITUDE;
			AddTone(buffer, pad);
		}
	}
}

void SoundSynth::AddMusicArpeggio(std::vector<float>& buffer)
{
	// コードごとの、アルペジオで使う5つの音（低い順）
	static constexpr int ARPEGGIO_NOTES[MUSIC_CHORD_COUNT][ARPEGGIO_NOTE_COUNT] =
	{
		{ NOTE_D4,  NOTE_F4,  NOTE_A4, NOTE_D5, NOTE_E5 },	// Dm（一番上のミが、少し不思議な色を足す）
		{ NOTE_BB3, NOTE_D4,  NOTE_F4, NOTE_A4, NOTE_D5 },	// B♭maj7
		{ NOTE_G3,  NOTE_BB3, NOTE_D4, NOTE_F4, NOTE_A4 },	// Gm7
		{ NOTE_A3,  NOTE_D4,  NOTE_E4, NOTE_A4, NOTE_D5 },	// Asus4
	};

	// 弾く順番。数字は上の5つのうち何番目か。休みを入れて、せわしなくならないようにしてある
	constexpr int R = ARPEGGIO_REST;
	static constexpr int PATTERN[ARPEGGIO_STEP_COUNT] =
	{
		0, 2, 3, 4, R, 3, 2, R,
		1, 2, 3, R, 4, R, 2, R,
	};

	// 指ではじくハープのような音色。倍音は少なめで、高い倍音ほど早く消える
	static constexpr Partial HARP[] =
	{
		{ 1.0f, 1.00f, 1.00f },
		{ 2.0f, 0.32f, 0.55f },
		{ 3.0f, 0.12f, 0.35f },
	};

	for (int chord = 0; chord < MUSIC_CHORD_COUNT; chord++)
	{
		for (int step = 0; step < ARPEGGIO_STEP_COUNT; step++)
		{
			if (PATTERN[step] == ARPEGGIO_REST)
			{
				continue;
			}

			const float startSec = MUSIC_CHORD_SEC * static_cast<float>(chord) + ARPEGGIO_STEP_SEC * static_cast<float>(step);
			const bool isOnBeat = (step % 2 == 0);
			Tone pluck = MakeTone(startSec, NoteFrequency(ARPEGGIO_NOTES[chord][PATTERN[step]]), isOnBeat ? 1.0f : ARPEGGIO_OFFBEAT_AMPLITUDE, ARPEGGIO_DECAY_SEC);
			pluck.attackSec = 0.004f;
			pluck.wrapsAround = true;
			AddPartials(buffer, pluck, HARP, std::size(HARP));
		}
	}
}

// ---------------------------------------------------------------------------
// 部品
// ---------------------------------------------------------------------------

SoundSynth::Tone SoundSynth::MakeTone(float startSec, float frequency, float amplitude, float decaySec)
{
	Tone tone;
	tone.startSec = startSec;
	tone.frequency = frequency;
	tone.amplitude = amplitude;
	tone.decaySec = decaySec;
	return tone;
}

void SoundSynth::AddTone(std::vector<float>& buffer, const Tone& tone)
{
	const size_t startIndex = ToSampleCount(tone.startSec);
	const size_t length = ToSampleCount((tone.lengthSec > 0.0f) ? tone.lengthSec : tone.decaySec * DECAY_TO_SILENCE);
	if (length == 0)
	{
		return;
	}
	if (!tone.wrapsAround && buffer.size() < startIndex + length)
	{
		buffer.resize(startIndex + length, 0.0f);
	}
	if (buffer.empty())
	{
		return;
	}

	// 短い音で立ち上がりと消え際が重ならないよう、それぞれ長さの半分までに抑える
	const size_t attackLength = std::min(ToSampleCount(tone.attackSec), length / 2);
	const size_t releaseLength = std::min(ToSampleCount(tone.releaseSec), length / 2);
	const size_t releaseStart = length - releaseLength;
	const size_t glideLength = (tone.glideSec > 0.0f) ? ToSampleCount(tone.glideSec) : length;

	// 高さは「毎回同じ数を掛ける」ことで滑らせる。足し算で変えるより、耳には均等な速さで変わって聞こえる
	const bool hasGlide = (tone.endFrequency > 0.0f && glideLength > 0);
	const float glidePerSample = hasGlide ? std::pow(tone.endFrequency / tone.frequency, 1.0f / static_cast<float>(glideLength)) : 1.0f;
	const float decayPerSample = DecayPerSample(tone.decaySec);
	const float fmDecayPerSample = DecayPerSample(tone.fmDecaySec);
	const bool hasFm = (tone.fmRatio > 0.0f && tone.fmDepth > 0.0f);

	// phase は「波1つぶんのうち、今どこまで進んだか」を 0～1 で表す。1サンプルごとに phaseStep ずつ進める。
	// 「時刻 × 高さ」で毎回計算し直さないのは、高さを滑らせたときに波がつながらなくなるのと、時刻が大きくなると float の精度が足りなくなるため
	float phase = 0.0f;
	float fmPhase = 0.0f;
	float phaseStep = tone.frequency / SAMPLE_RATE_F;
	float decayGain = 1.0f;
	float fmDepth = tone.fmDepth;

	// 高さも音色も変わらない音は、sin を毎回計算する代わりに「円の上を一定の角度ずつ回る点の高さ」として波を作る。
	// sin の計算は重く、BGM では数千万回になる。掛け算と足し算だけで済むこの方法にすると、起動時の待ち時間が何分の一にもなる
	const bool isSteady = !hasGlide && !hasFm;
	const float halfTurn = PI * tone.frequency / SAMPLE_RATE_F;
	const float turn = 2.0f * std::sin(halfTurn);
	float circleSin = 0.0f;
	float circleCos = std::cos(halfTurn);

	// はみ出したら頭へ回り込む（ループする曲）。ループしない音は、上で伸ばしてあるので回り込まない
	size_t index = startIndex % buffer.size();

	for (size_t i = 0; i < length; i++)
	{
		float wave = 0.0f;
		if (isSteady)
		{
			// 点を turn の分だけ回す。circleSin が sin と同じ形で上下する
			wave = circleSin;
			circleSin += turn * circleCos;
			circleCos -= turn * circleSin;
		}
		else
		{
			float angle = TWO_PI * phase;
			if (hasFm)
			{
				// 波の進み具合そのものを、別の波で前後に揺らす。揺れが速いので、高さの揺れではなく音色の変化として聞こえる
				angle += fmDepth * std::sin(TWO_PI * fmPhase);
				fmPhase += phaseStep * tone.fmRatio;
				if (fmPhase >= 1.0f)
				{
					fmPhase -= 1.0f;
				}
				fmDepth *= fmDecayPerSample;
			}
			wave = std::sin(angle);

			// 波1つぶん進みきったら、また頭から
			phase += phaseStep;
			if (phase >= 1.0f)
			{
				phase -= 1.0f;
			}
			if (i < glideLength)
			{
				phaseStep *= glidePerSample;
			}
		}

		// 鳴り始めと鳴り終わりは、必ず 0 からなめらかにつなぐ
		float gain = tone.amplitude * decayGain;
		if (i < attackLength)
		{
			gain *= FadeCurve(static_cast<float>(i) / static_cast<float>(attackLength));
		}
		if (i >= releaseStart)
		{
			gain *= FadeCurve(static_cast<float>(length - 1 - i) / static_cast<float>(releaseLength));
		}
		buffer[index] += gain * wave;

		decayGain *= decayPerSample;
		index++;
		if (index == buffer.size())
		{
			index = 0;
		}
	}
}

void SoundSynth::AddPartials(std::vector<float>& buffer, const Tone& baseTone, const Partial* partials, size_t partialCount)
{
	for (size_t i = 0; i < partialCount; i++)
	{
		Tone tone = baseTone;
		tone.frequency *= partials[i].ratio;
		tone.endFrequency *= partials[i].ratio;
		tone.amplitude *= partials[i].amplitude;
		tone.decaySec *= partials[i].decayScale;
		AddTone(buffer, tone);
	}
}

void SoundSynth::AddChime(std::vector<float>& buffer, float startSec, float frequency, float amplitude, float decaySec)
{
	// 小さな鐘の音色。一番上の倍音だけ 4 倍から少し外してあり、これが「チーン」というきらめきになる
	static constexpr Partial CHIME[] =
	{
		{ 1.0f, 1.00f, 1.00f },
		{ 2.0f, 0.35f, 0.60f },
		{ 3.0f, 0.14f, 0.40f },
		{ 4.2f, 0.07f, 0.25f },
	};
	AddPartials(buffer, MakeTone(startSec, frequency, amplitude, decaySec), CHIME, std::size(CHIME));
}

void SoundSynth::AddNoise(std::vector<float>& buffer, const Noise& noise, Random& random)
{
	const size_t startIndex = ToSampleCount(noise.startSec);
	const size_t length = ToSampleCount((noise.lengthSec > 0.0f) ? noise.lengthSec : noise.decaySec * DECAY_TO_SILENCE);
	if (length == 0)
	{
		return;
	}
	if (buffer.size() < startIndex + length)
	{
		buffer.resize(startIndex + length, 0.0f);
	}

	const size_t attackLength = std::min(ToSampleCount(noise.attackSec), length / 2);
	const size_t releaseLength = std::min(ToSampleCount(NOISE_RELEASE_SEC), length / 2);
	const size_t releaseStart = length - releaseLength;
	const bool hasSweep = (noise.endLowpassHz > 0.0f);
	const float cutoffPerSample = hasSweep ? std::pow(noise.endLowpassHz / noise.lowpassHz, 1.0f / static_cast<float>(length)) : 1.0f;
	const float decayPerSample = DecayPerSample(noise.decaySec);
	const float highpassAmount = SmoothingAmount(noise.highpassHz);

	float cutoff = noise.lowpassHz;
	float lowFirst = 0.0f;
	float lowSecond = 0.0f;
	float lowForHighpass = 0.0f;
	float decayGain = 1.0f;

	for (size_t i = 0; i < length; i++)
	{
		// でたらめな数をそのまま並べると「シャー」という、全部の高さが混ざった音（ホワイトノイズ）になる
		const float white = random.NextRange(-1.0f, 1.0f);

		// 「前の値へ少しずつ近づける」だけで、細かい（＝高い）揺れがならされて消える。これがローパスフィルタ。
		// 同じことを2回通すと、高い成分がよりしっかり落ちる
		const float amount = SmoothingAmount(cutoff);
		lowFirst += (white - lowFirst) * amount;
		lowSecond += (lowFirst - lowSecond) * amount;
		float value = lowSecond;

		if (noise.highpassHz > 0.0f)
		{
			// 低い成分だけを取り出して、元から引く。残るのは高い成分（ハイパスフィルタ）
			lowForHighpass += (value - lowForHighpass) * highpassAmount;
			value -= lowForHighpass;
		}

		// 削った分だけ音が小さくなるので、残した幅に合わせて持ち上げる。こうしておくと、どの設定でも amplitude がだいたい同じ大きさを表す
		const float makeupGain = std::max(std::sqrt(SAMPLE_RATE_F / (cutoff * NOISE_BANDWIDTH_FACTOR)), 1.0f);

		float gain = noise.amplitude * makeupGain * decayGain;
		if (i < attackLength)
		{
			gain *= FadeCurve(static_cast<float>(i) / static_cast<float>(attackLength));
		}
		if (i >= releaseStart)
		{
			gain *= FadeCurve(static_cast<float>(length - 1 - i) / static_cast<float>(releaseLength));
		}
		buffer[startIndex + i] += gain * value;

		cutoff *= cutoffPerSample;
		decayGain *= decayPerSample;
	}
}

void SoundSynth::AddEcho(std::vector<float>& buffer, float delaySec, float feedback, bool wrapsAround)
{
	const size_t delay = ToSampleCount(delaySec);
	const size_t sourceLength = buffer.size();
	if (sourceLength == 0 || delay == 0)
	{
		return;
	}

	// やまびこの元になる音。元の音より少しこもらせておく。
	// ループする曲では、フィルタが「前の周の終わり」を引きずった状態で頭に入らないと継ぎ目ができる。1周ぶん空回ししてから本番にする
	std::vector<float> echoSource(sourceLength, 0.0f);
	const float amount = SmoothingAmount(ECHO_LOWPASS_HZ);
	const int passCount = wrapsAround ? 2 : 1;
	float low = 0.0f;
	for (int pass = 0; pass < passCount; pass++)
	{
		for (size_t i = 0; i < sourceLength; i++)
		{
			low += (buffer[i] - low) * amount;
			echoSource[i] = low;
		}
	}

	if (!wrapsAround)
	{
		buffer.resize(sourceLength + delay * ECHO_REPEAT_COUNT, 0.0f);
	}

	// 1回返ってくるたびに feedback 倍に小さくなる
	float gain = 1.0f;
	for (int repeat = 1; repeat <= ECHO_REPEAT_COUNT; repeat++)
	{
		gain *= feedback;
		size_t index = (delay * static_cast<size_t>(repeat)) % buffer.size();
		for (size_t i = 0; i < sourceLength; i++)
		{
			buffer[index] += echoSource[i] * gain;
			index++;
			if (index == buffer.size())
			{
				index = 0;
			}
		}
	}
}

void SoundSynth::SoftClip(std::vector<float>& buffer, float drive)
{
	// tanh は、小さい値はほぼそのまま通し、大きい値は ±1 の手前でなだらかに頭打ちにする。
	// 先に大きさをそろえておかないと、音によって丸まり方が変わってしまう
	Normalize(buffer, 1.0f);
	const float scale = 1.0f / std::tanh(drive);
	for (float& sample : buffer)
	{
		sample = std::tanh(sample * drive) * scale;
	}
}

void SoundSynth::FinishEffect(std::vector<float>& buffer, float peak)
{
	// ごく低い成分だけを取り出して引き、波形の中心を 0 に戻す。中心がずれたままだと、鳴り終わりで「ボツッ」と鳴る
	const float amount = SmoothingAmount(DC_CUT_HZ);
	float low = 0.0f;
	for (float& sample : buffer)
	{
		low += (sample - low) * amount;
		sample -= low;
	}

	// 最初と最後の1個が必ず 0 になるように、両端をなめらかに下げる
	const size_t fadeInLength = std::min(ToSampleCount(EDGE_FADE_IN_SEC), buffer.size());
	for (size_t i = 0; i < fadeInLength; i++)
	{
		buffer[i] *= FadeCurve(static_cast<float>(i) / static_cast<float>(fadeInLength));
	}
	const size_t fadeOutLength = std::min(ToSampleCount(EDGE_FADE_OUT_SEC), buffer.size());
	for (size_t i = 0; i < fadeOutLength; i++)
	{
		buffer[buffer.size() - 1 - i] *= FadeCurve(static_cast<float>(i) / static_cast<float>(fadeOutLength));
	}

	Normalize(buffer, peak);
}

void SoundSynth::FinishLoop(std::vector<float>& buffer, float peak)
{
	if (buffer.empty())
	{
		return;
	}

	// ループする曲は両端を下げてはいけない（そこが継ぎ目の「へこみ」になる）。全体から平均を引くだけにする
	float sum = 0.0f;
	for (const float sample : buffer)
	{
		sum += sample;
	}
	const float average = sum / static_cast<float>(buffer.size());
	for (float& sample : buffer)
	{
		sample -= average;
	}

	Normalize(buffer, peak);
}

void SoundSynth::Normalize(std::vector<float>& buffer, float peak)
{
	float currentPeak = 0.0f;
	for (const float sample : buffer)
	{
		currentPeak = std::max(currentPeak, std::abs(sample));
	}
	if (currentPeak <= 0.0f)
	{
		return;
	}

	const float scale = peak / currentPeak;
	for (float& sample : buffer)
	{
		sample *= scale;
	}
}

float SoundSynth::NoteFrequency(int note)
{
	// 1オクターブ（鍵盤 12 個ぶん）上がると、高さはちょうど 2 倍になる
	return NOTE_A4_HZ * std::pow(2.0f, static_cast<float>(note - NOTE_A4) / NOTES_PER_OCTAVE);
}

float SoundSynth::FadeCurve(float progress)
{
	// 3x² - 2x³。0 と 1 の所で傾きが 0 になる S 字で、cos を使うより速い。音量の変わり始めと変わり終わりに角ができない
	return progress * progress * (3.0f - 2.0f * progress);
}

float SoundSynth::SmoothingAmount(float cutoffHz)
{
	if (cutoffHz <= 0.0f)
	{
		return 0.0f;
	}
	return 1.0f - std::exp(-TWO_PI * cutoffHz / SAMPLE_RATE_F);
}

float SoundSynth::DecayPerSample(float timeSec)
{
	if (timeSec <= 0.0f)
	{
		return 1.0f;
	}
	return std::exp(-1.0f / (timeSec * SAMPLE_RATE_F));
}

size_t SoundSynth::ToSampleCount(float sec)
{
	// 0.5 を足してから切り捨てると、四捨五入になる
	return static_cast<size_t>(std::max(sec, 0.0f) * SAMPLE_RATE_F + 0.5f);
}
