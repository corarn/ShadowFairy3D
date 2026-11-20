#include "core/App.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
#include "audio/AudioDump.h"
#include "core/BotTest.h"
#include <Windows.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>
#include "core/FrameTimer.h"
#include "core/KeyboardInput.h"
#include "core/PngWriter.h"
#include "core/Window.h"
#include "game/BotPlayer.h"
#include "render/ScreenCapture.h"
#include "scene/GameHud.h"

namespace
{
	// できあがった絵（8 ビットの RGBA）を CPU へ読み戻し、ピクセルごとの明るさ（0～255）にする。ちらつきの計測用。
	// 1 チャンネルの画像なら、その値をそのまま返す（R8 = 動くキャラクターの印は 0～255、R16F = 動く光るものの印は光の明るさ）
	bool ReadLuminance(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture, std::vector<float>& luminance)
	{
		D3D11_TEXTURE2D_DESC description{};
		texture->GetDesc(&description);
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		description.MiscFlags = 0;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
		if (FAILED(device->CreateTexture2D(&description, nullptr, &staging)))
		{
			return false;
		}
		context->CopyResource(staging.Get(), texture);
		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		{
			return false;
		}
		const bool isSingleChannel = (description.Format == DXGI_FORMAT_R8_UNORM);
		const bool isHalfFloat = (description.Format == DXGI_FORMAT_R16_FLOAT);
		luminance.resize(static_cast<size_t>(description.Width) * description.Height);
		for (uint32_t y = 0; y < description.Height; y++)
		{
			const uint8_t* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
			for (uint32_t x = 0; x < description.Width; x++)
			{
				float& value = luminance[static_cast<size_t>(y) * description.Width + x];
				if (isSingleChannel)
				{
					value = static_cast<float>(row[x]);
					continue;
				}
				if (isHalfFloat)
				{
					value = DirectX::PackedVector::XMConvertHalfToFloat(reinterpret_cast<const DirectX::PackedVector::HALF*>(row)[x]);
					continue;
				}
				const uint8_t* texel = row + static_cast<size_t>(x) * 4;
				value = 0.2126f * texel[0] + 0.7152f * texel[1] + 0.0722f * texel[2];
			}
		}
		context->Unmap(staging.Get(), 0);
		return true;
	}
}

int App::Run(const CommandLine& commandLine)
{
	// 音の書き出しは絵を使わないので、描画の準備をする前に済ませて終わる
	if (!commandLine.GetAudioDumpFolder().empty())
	{
		return AudioDump::WriteAll(commandLine.GetAudioDumpFolder()) ? EXIT_OK : EXIT_INITIALIZE_FAILED;
	}

	// ボットの通しプレイは、ルールだけを動かす。絵も音も使わないので、ここで済ませて終わる
	if (commandLine.GetBotTestGames() > 0)
	{
		return BotTest::Run(commandLine.GetBotTestGames(), commandLine.GetBotTestMode()) ? EXIT_OK : EXIT_INITIALIZE_FAILED;
	}

	if (!Initialize(commandLine))
	{
		m_graphics.ReportDebugMessages();
		std::cout << "[app] initialize failed" << std::endl;
		return EXIT_INITIALIZE_FAILED;
	}

	if (commandLine.GetPadTestSec() > 0.0f)
	{
		return RunPadTest(commandLine.GetPadTestSec());
	}
	if (commandLine.IsBenchmarkMode())
	{
		return RunBenchmark(commandLine);
	}
	if (commandLine.IsCaptureMode())
	{
		return RunCapture(commandLine);
	}
	return RunWindowed(commandLine.GetSmokeFrames(), commandLine.GetVolume());
}

bool App::Initialize(const CommandLine& commandLine)
{
	m_width = commandLine.GetWidth();
	m_height = commandLine.GetHeight();
	m_startsAtBoss = commandLine.StartsAtBoss();
	if (commandLine.GetDifficultyName() == "easy") { m_difficulty = Difficulty::Easy; }
	if (commandLine.GetDifficultyName() == "hard") { m_difficulty = Difficulty::Hard; }
	m_game.SetDifficulty(m_difficulty);

	// 難しさは「次に始めたとき」から効く。Game は作られた時点で、もう「ふつう」で始まっているので、ここで始め直す。
	// （始め直さないと、撮影モードや計測で、最大 HP と最初の敵の数だけ「ふつう」のままになる）
	m_game.Reset();

	const std::wstring root = FindProjectRoot();
	if (root.empty())
	{
		std::cout << "[app] shaders folder not found" << std::endl;
		return false;
	}

	if (!m_graphics.Initialize())
	{
		return false;
	}

	ID3D11Device* device = m_graphics.GetDevice();
	ID3D11DeviceContext* context = m_graphics.GetContext();
	m_shaders.Initialize(device, root + L"/shaders");

	const uint64_t bakeStartUs = FrameTimer::GetNowUs();
	if (!m_textureBaker.Bake(device, context, &m_shaders))
	{
		return false;
	}
	std::cout << "[app] baked surface textures in " << (FrameTimer::GetNowUs() - bakeStartUs) / 1000 << " ms" << std::endl;

	if (!m_renderer.Initialize(device, context, &m_shaders, m_width, m_height))
	{
		return false;
	}
	m_renderer.SetSurfaceTextures(
		m_textureBaker.GetFloorA().GetShaderResourceView(), m_textureBaker.GetFloorB().GetShaderResourceView(),
		m_textureBaker.GetWallA().GetShaderResourceView(), m_textureBaker.GetWallB().GetShaderResourceView());
	m_renderer.SetDebugView(commandLine.GetDebugView());
	m_renderer.SetTemporalEnabled(commandLine.IsTemporalEnabled());
	m_renderer.SetShadowBounds(DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f), ARENA_SHADOW_RADIUS);

	// モデルの置き場所。この下は、種類ごとのフォルダ（cat・fused_cat・enemy/slime・enemy/tank・enemy/ranged・enemy/turret・boss・item・stage/…・test）に分けてある。
	// どのフォルダの何を読むかは、読む側（GameView・BossView・ArenaScene）に書いてある。控室の lobby_*.sfm だけは、この直下にある
	const std::wstring modelDirectory = root + L"/assets/models";
	if (!m_hud.Initialize(device, &m_shaders) || !m_hudImages.Initialize(device, context, root + L"/assets/text")
		|| !m_materialTestScene.Initialize(device) || !m_arenaScene.Initialize(device, modelDirectory) || !m_lobbyScene.Initialize(device, modelDirectory)
		|| !m_gameView.Initialize(device, modelDirectory))
	{
		return false;
	}

	// シェーダーは最初に使うときにコンパイルされる。遊び始めてから止まらないよう、ここで1枚描いて全部済ませておく
	const uint64_t warmUpStartUs = FrameTimer::GetNowUs();
	GameHud::Prewarm(m_hud, m_height);
	m_gameView.Update(m_game, 0.0f);
	RenderGameFrame();
	// 1 枚描いただけでは使われないシェーダー（予告で床を暗くする処理など）も、ここで済ませる。
	// これより後にコンパイルが起きたら、済ませ忘れとして数える（撮影・計測・通しテストのログに数を出す）
	m_renderer.PrecompileConditionalShaders();
	m_shaders.SetWarmUpFinished();
	std::cout << "[app] compiled shaders in " << (FrameTimer::GetNowUs() - warmUpStartUs) / 1000 << " ms" << std::endl;
	return !m_shaders.HasErrors();
}

GameInput App::ReadPlayerInput() const
{
	GameInput input = KeyboardInput::Read();
	m_gamepad.AddTo(input);

	// 「右へ」は画面の右、「上へ」は画面の奥。それぞれが地面の上でどの向きかを GameView に聞いて、足し合わせる
	const Vec2 screenRight = m_gameView.GetScreenRight();
	const Vec2 screenForward = m_gameView.GetScreenForward();
	for (PlayerInput& player : input.players)
	{
		player.move = screenRight * player.move.x + screenForward * player.move.y;
	}
	return input;
}

int App::RunPadTest(float durationSec)
{
	Window window;
	if (!window.Create(L"ShadowFairy 3D pad test", m_width, m_height, false) || !m_gamepad.Register(window.GetHandle()))
	{
		std::cout << "[pad] could not start listening" << std::endl;
		return EXIT_INITIALIZE_FAILED;
	}
	window.SetGamepad(&m_gamepad);

	const uint64_t startUs = FrameTimer::GetNowUs();
	const uint64_t durationUs = static_cast<uint64_t>(durationSec * US_PER_SEC);
	constexpr uint64_t LOG_INTERVAL_US = 500000;
	uint64_t nextLogUs = 0;
	bool wasEverConnected = false;
	while (window.PumpMessages() && FrameTimer::GetNowUs() - startUs < durationUs)
	{
		const uint64_t elapsedUs = FrameTimer::GetNowUs() - startUs;
		if (elapsedUs >= nextLogUs)
		{
			nextLogUs += LOG_INTERVAL_US;
			const GamepadState& state = m_gamepad.GetState();
			wasEverConnected = wasEverConnected || m_gamepad.IsConnected();
			std::cout << "[pad] connected " << (m_gamepad.IsConnected() ? "yes" : "no")
				<< "  report id " << m_gamepad.GetLastReportId() << " size " << m_gamepad.GetLastReportSize()
				<< "  L(" << state.leftStick.x << ", " << state.leftStick.y << ")"
				<< "  R(" << state.rightStick.x << ", " << state.rightStick.y << ")"
				<< "  buttons"
				<< (state.isCrossDown ? " cross" : "") << (state.isCircleDown ? " circle" : "")
				<< (state.isSquareDown ? " square" : "") << (state.isTriangleDown ? " triangle" : "")
				<< (state.isL1Down ? " L1" : "") << (state.isL2Down ? " L2" : "")
				<< (state.isR1Down ? " R1" : "") << (state.isR2Down ? " R2" : "")
				<< (state.isOptionsDown ? " options" : "")
				<< (state.isDpadLeftDown ? " dpad-left" : "") << (state.isDpadRightDown ? " dpad-right" : "") << "  raw";
			for (uint32_t i = 0; i < GamepadInput::RAW_PREVIEW_SIZE; i++)
			{
				std::cout << " " << static_cast<int>(m_gamepad.GetLastReportBytes()[i]);
			}
			std::cout << std::endl;
		}
		Sleep(1);
	}
	std::cout << "[pad] " << (wasEverConnected ? "controller data was received" : "no controller data was received") << std::endl;
	return wasEverConnected ? EXIT_OK : EXIT_INITIALIZE_FAILED;
}

void App::ShowTitle()
{
	// タイトルの後ろでは、練習用の状態（敵が出ない）のゲームを動かして、猫とリングを見せておく
	m_screen = AppScreen::Title;
	m_game.StartTutorial();
	m_gameView.SetCameraMode(CameraMode::Title);
	m_gameView.SnapCamera();
	m_renderer.ResetTemporalHistory();
	m_fadeRemainingSec = FADE_SEC;
	m_screenElapsedSec = 0.0f;
}

void App::StartTutorial()
{
	m_screen = AppScreen::Tutorial;
	m_tutorial.Start(m_game);
	m_gameView.SetCameraMode(CameraMode::Follow);
	m_gameView.SnapCamera();
	m_renderer.ResetTemporalHistory();
	m_fadeRemainingSec = FADE_SEC;
	m_screenElapsedSec = 0.0f;
}

void App::StartLobby()
{
	m_screen = AppScreen::Lobby;
	m_lobby.Start(m_game);
	m_gameView.SetCameraMode(CameraMode::Follow);
	m_gameView.SnapCamera();
	m_renderer.ResetTemporalHistory();
	m_fadeRemainingSec = FADE_SEC;
	m_screenElapsedSec = 0.0f;
}

void App::StartGame()
{
	m_screen = AppScreen::Game;
	if (m_startsAtBoss)
	{
		m_game.StartBossFight(false);
	}
	else
	{
		m_game.Reset();
	}
	m_gameView.SetCameraMode(CameraMode::Follow);
	m_gameView.SnapCamera();
	m_renderer.ResetTemporalHistory();
	m_fadeRemainingSec = FADE_SEC;
	m_screenElapsedSec = 0.0f;
}

void App::HandleMenu(const MenuInput& menu, Window& window)
{
	// 押しっぱなしで何度も反応しないよう、「前は離れていて、今は押されている」ときだけ動かす
	const bool isConfirmPressed = menu.isConfirmDown && !m_previousMenu.isConfirmDown;
	const bool isTutorialPressed = menu.isTutorialDown && !m_previousMenu.isTutorialDown;
	const bool isBackPressed = menu.isBackDown && !m_previousMenu.isBackDown;
	const bool isQuitPressed = menu.isQuitDown && !m_previousMenu.isQuitDown;
	const bool isDirectionPressed = (menu.direction != 0) && (menu.direction != m_previousMenu.direction);
	m_previousMenu = menu;

	// タイトルでは、左右で難しさを選ぶ。端では止まる
	if (m_screen == AppScreen::Title && isDirectionPressed)
	{
		const int lastIndex = static_cast<int>(Difficulty::Count) - 1;
		const int nextIndex = static_cast<int>(m_difficulty) + menu.direction;
		if (nextIndex >= 0 && nextIndex <= lastIndex)
		{
			m_difficulty = static_cast<Difficulty>(nextIndex);
			m_game.SetDifficulty(m_difficulty);
			m_audio.Play(SoundId::CursorMoved);
		}
	}

	switch (m_screen)
	{
	case AppScreen::Title:
		// まず控室へ。ボスだけ練習するとき（--start boss）は、控室を飛ばしてすぐ戦いへ
		if (isConfirmPressed && m_startsAtBoss) { StartGame(); }
		else if (isConfirmPressed) { StartLobby(); }
		else if (isTutorialPressed) { StartTutorial(); }
		else if (isQuitPressed) { window.Close(); }
		break;
	case AppScreen::Tutorial:
		if (isBackPressed) { ShowTitle(); }
		else if (isConfirmPressed && m_tutorial.IsFinished()) { StartGame(); }
		break;
	case AppScreen::Lobby:
		if (isBackPressed) { ShowTitle(); }
		break;
	case AppScreen::Game:
		if (isBackPressed) { ShowTitle(); }
		break;
	}
}

void App::StepScreen(const GameInput& input, uint64_t deltaUs)
{
	const float deltaSec = static_cast<float>(deltaUs) / US_PER_SEC;
	m_screenElapsedSec += deltaSec;
	m_fadeRemainingSec = (m_fadeRemainingSec > deltaSec) ? (m_fadeRemainingSec - deltaSec) : 0.0f;

	// タイトルでは猫を動かさない（キーを押しても、後ろの猫が動いてしまわないように）
	StepGame((m_screen == AppScreen::Title) ? GameInput() : input, deltaUs);
	if (m_screen == AppScreen::Tutorial)
	{
		m_tutorial.Update(m_game, deltaSec);
	}
	if (m_screen == AppScreen::Lobby)
	{
		// 2体がポータルの前にそろって、進み具合がいっぱいになったら、戦いへ出発する
		m_lobby.Update(m_game, deltaSec);
		if (m_lobby.IsDeparting())
		{
			StartGame();
		}
	}
}

void App::StepGame(const GameInput& input, uint64_t deltaUs)
{
	const float deltaSec = static_cast<float>(deltaUs) / US_PER_SEC;

	// 命中の瞬間のヒットストップと、新しい敵を見せている間は、ルールの時間を進めない（0 を渡すと Game は何もしない）。
	// 演出のほうは、その間も本当の時間で進める
	// 止めていない間は、演出の側が決めた速さ（スローなら 1 より小さい）を掛けて渡す
	const uint64_t scaledDeltaUs = static_cast<uint64_t>(static_cast<float>(deltaUs) * m_gameView.GetGameTimeScale());
	m_game.Update(input, m_gameView.IsFreezingGame() ? 0 : scaledDeltaUs);
	PlayEventSounds(deltaSec);
	m_gameView.Update(m_game, deltaSec);
	m_arenaScene.Update(deltaSec);
	m_lobbyScene.Update(deltaSec);
}

void App::PlayEventSounds(float deltaSec)
{
	// 予告円は敵の数だけ次々に出るので、ほかの音より控えめに鳴らす
	constexpr float AOE_VOLUME = 0.6f;

	// 経験値の玉は、1 分に何十個も拾うので、小さく鳴らす
	constexpr float ORB_VOLUME = 0.55f;

	// この秒数以内に次の玉を拾ったら「続けて拾った」とみなし、音を 1 段高くする（間があいたら、いちばん低い音に戻す）
	constexpr float ORB_CHAIN_SEC = 0.6f;

	// 玉を拾う音。続けて拾うほど後ろの音（高い音）になり、最後の音で止まる
	constexpr SoundId ORB_SOUNDS[] = { SoundId::OrbCollected, SoundId::OrbCollectedStep1, SoundId::OrbCollectedStep2, SoundId::OrbCollectedStep3 };
	constexpr int ORB_SOUND_COUNT = static_cast<int>(sizeof(ORB_SOUNDS) / sizeof(ORB_SOUNDS[0]));

	// タイミング打ちは、数秒に 1 回鳴りうるので、少し小さめに鳴らす
	constexpr float TIMING_VOLUME = 0.7f;

	// 串刺し（1 回の片道で 2 体以上倒した）の音。倒した数が 2・3・4・5 以上で、1 段ずつ高く明るい音になる。
	// 音そのものが段ごとに大きく作ってあるので、鳴らす大きさは同じにする
	constexpr SoundId MULTI_KILL_SOUNDS[] = { SoundId::MultiKill2, SoundId::MultiKill3, SoundId::MultiKill4, SoundId::MultiKill5 };
	constexpr int MULTI_KILL_SOUND_COUNT = static_cast<int>(sizeof(MULTI_KILL_SOUNDS) / sizeof(MULTI_KILL_SOUNDS[0]));
	constexpr int MULTI_KILL_FIRST_COUNT = 2;	// 出来事が出始める数（2 体目から）
	constexpr float MULTI_KILL_VOLUME = 0.8f;

	// 倒した敵の半径がこれ以上なら「大きい敵」（よろいの敵 0.62・固定砲台 0.50。小さい敵は 0.42）。重い音で鳴らす
	constexpr float HEAVY_KILL_RADIUS = 0.48f;

	// 固定砲台が撃った音・切り札がたまった音の大きさ（何度も鳴るので、少し控えめ）
	constexpr float TURRET_FIRE_VOLUME = 0.8f;
	constexpr float TIMING_CHARGED_VOLUME = 0.6f;

	// ボスを止めた一撃の音の大きさ（割れる音 BossBreak と同じフレームに重ねるので、下げる）
	constexpr float BOSS_BREAK_HIT_VOLUME = 0.7f;

	m_orbChainRemainingSec = (m_orbChainRemainingSec > deltaSec) ? (m_orbChainRemainingSec - deltaSec) : 0.0f;

	// このフレームの串刺しのうち、いちばん大きい数（リングが同じフレームに 3～5 体倒すと、出来事が 2・3・4…と並ぶ。
	// 段ごとに別の音なので、そのまま全部鳴らすと 4 つ重なって音が割れる。いちばん上の段を 1 回だけ鳴らす）
	int multiKillCount = 0;

	// ボスの攻撃のうち、この半径以上のものは重い音で鳴らす
	constexpr float BOSS_HEAVY_SOUND_RADIUS = 4.0f;

	for (const GameEvent& event : m_game.GetEvents())
	{
		switch (event.kind)
		{
		case GameEventKind::RingHit:		m_audio.Play(SoundId::RingHit); break;
		case GameEventKind::BulletHit:		m_audio.Play(SoundId::BulletHit); break;
		case GameEventKind::EnemyKilled:
			// 大きい敵は重い音で（見た目の「大」の段 = 長い止まり・スローと合わせる）。得点 0 は「ボスの前に退いた」だけなので、軽い音のまま
			m_audio.Play((event.value > 0 && event.radius >= HEAVY_KILL_RADIUS) ? SoundId::KillHeavy : SoundId::EnemyKilled);
			break;
		case GameEventKind::PlayerHurt:
			// 2 回分以上減ったとき（2 体が同時に食らった・重い攻撃）は、もっと重い音。どちらか 1 つだけ鳴らす（両方だと、重なって割れる）
			m_audio.Play((event.value >= 2) ? SoundId::PlayerHurtDouble : SoundId::PlayerHurt);
			break;
		case GameEventKind::PlayerShot:		m_audio.Play(SoundId::PlayerShot); break;
		case GameEventKind::EnemyShot:		m_audio.Play(SoundId::EnemyShot); break;
		case GameEventKind::AoeStarted:
			// value が 1 なら、固定砲台が砲弾を撃った（離れた所から飛んで来る）。足元に出す予告とは別の音にする
			if (event.value == 1) { m_audio.Play(SoundId::TurretFire, TURRET_FIRE_VOLUME); }
			else { m_audio.Play(SoundId::AoeStarted, AOE_VOLUME); }
			break;
		case GameEventKind::AoeExploded:	m_audio.Play(SoundId::AoeExploded, AOE_VOLUME); break;
		case GameEventKind::AoeCancelled:	m_audio.Play(SoundId::ShellFizzle, AOE_VOLUME); break;
		case GameEventKind::MultiKill:
			multiKillCount = std::max(multiKillCount, event.value);
			break;
		case GameEventKind::StageCleared:	m_audio.Play(SoundId::StageCleared); break;
		case GameEventKind::UpgradeCursorMoved:	m_audio.Play(SoundId::CursorMoved); break;
		case GameEventKind::UpgradeChosen:	m_audio.Play(SoundId::UpgradeChosen); break;
		case GameEventKind::LightningStruck:	m_audio.Play(SoundId::Lightning); break;
		case GameEventKind::ShockwaveBurst:	m_audio.Play(SoundId::Shockwave); break;
		case GameEventKind::EnemySpawned:	break;
		case GameEventKind::Dodged:		m_audio.Play(SoundId::Dodged); break;
		case GameEventKind::ShardsDropped:	break;
		case GameEventKind::ShardCollected:	m_audio.Play(SoundId::ShardCollected); break;
		case GameEventKind::FusionReady:	m_audio.Play(SoundId::FusionReady); break;
		case GameEventKind::FusionStarted:	m_audio.Play(SoundId::FusionStarted); break;
		case GameEventKind::FusionEnded:	m_audio.Play(SoundId::FusionEnded); break;
		case GameEventKind::BossAppeared:	break;
		case GameEventKind::BossLanded:		m_audio.Play(SoundId::BossSlam); break;
		case GameEventKind::BossRoared:		m_audio.Play(SoundId::BossRoar); break;
		case GameEventKind::BossCastStarted:	m_audio.Play(SoundId::BossWindup); break;
		case GameEventKind::BossStruck:
			// 小さい攻撃（チーズ・パンチ）は続けて出るので、軽い音にする。大きい攻撃だけ、重い音を鳴らす
			if (event.radius >= BOSS_HEAVY_SOUND_RADIUS) { m_audio.Play(SoundId::BossSlam); }
			else { m_audio.Play(SoundId::AoeExploded, AOE_VOLUME); }
			break;
		case GameEventKind::BossGimmickCleared:	m_audio.Play(SoundId::GimmickCleared); break;
		case GameEventKind::BossBroken:
			// 割れる音に、深い一撃を重ねる（見た目の「特大」の段 = 長い止まり・スローと合わせる）
			// 2 つを同じ大きさで重ねると、山の合計が 1 を超えて割れうるので、一撃のほうを少し下げる
			m_audio.Play(SoundId::BossBreak);
			m_audio.Play(SoundId::BossBreakHit, BOSS_BREAK_HIT_VOLUME);
			break;
		case GameEventKind::BossDefeated:	m_audio.Play(SoundId::BossRoar); break;
		case GameEventKind::GameOver:		m_audio.Play(SoundId::GameOver); break;
		case GameEventKind::GameCleared:	m_audio.Play(SoundId::GameCleared); break;
		case GameEventKind::OrbDropped:		break;
		case GameEventKind::OrbCollected:
			// 続けて拾ったら 1 段高い音にする（「まとめて拾うと気持ちいい」を音で伝える）。間があいていたら、いちばん低い音から
			m_orbChainStep = (m_orbChainRemainingSec > 0.0f) ? std::min(m_orbChainStep + 1, ORB_SOUND_COUNT - 1) : 0;
			m_orbChainRemainingSec = ORB_CHAIN_SEC;
			m_audio.Play(ORB_SOUNDS[m_orbChainStep], ORB_VOLUME);
			break;
		case GameEventKind::OrbExpired:		break;
		case GameEventKind::LevelUp:		m_audio.Play(SoundId::LevelUp); break;
		case GameEventKind::BossIncoming:	m_audio.Play(SoundId::BossRoar); break;
		case GameEventKind::TimingHit:		m_audio.Play(SoundId::TimingHit, TIMING_VOLUME); break;
		}
	}

	// 串刺しの音：倒した数が増えるほど、1 段ずつ高い音（まとめて倒すほど気持ちいい、を音でも伝える）
	if (multiKillCount >= MULTI_KILL_FIRST_COUNT)
	{
		m_audio.Play(MULTI_KILL_SOUNDS[std::clamp(multiKillCount - MULTI_KILL_FIRST_COUNT, 0, MULTI_KILL_SOUND_COUNT - 1)], MULTI_KILL_VOLUME);
	}

	// タイミング打ちの切り札が、敵を倒してためなおして、またたまった瞬間に鳴らす。目は猫とリングを見ているので、耳で「戻った」と分かるように。
	// ルールに出来事は無いので、ここで前のフレームと比べる。「前のフレームは、ためなおしている最中だった」ときだけ鳴らす
	// （見た目の側 GameView::IsTimingRecharging と同じ式。前は「使えない → 使える」だけで見ていたので、
	// 合体が解けた瞬間・やり直した最初のフレームにも鳴っていた）。時間が巻き戻った（やり直した）ときは、鳴らさない
	const bool isTimingRecharging = m_game.GetState() == GameState::Playing && !m_game.IsFused() && !m_game.IsTimingReady()
		&& m_game.GetBoostedTripsRemaining() == 0 && m_game.GetTimingCooldownProgress() < 1.0f;
	const bool hasGameRestarted = m_game.GetElapsedSec() < m_lastGameElapsedSec;
	if (m_wasTimingRecharging && !hasGameRestarted && m_game.IsTimingReady())
	{
		m_audio.Play(SoundId::TimingCharged, TIMING_CHARGED_VOLUME);
	}
	m_wasTimingRecharging = isTimingRecharging;
	m_lastGameElapsedSec = m_game.GetElapsedSec();
}

void App::BuildGameFrame()
{
	m_world.Clear();
	m_world.SetTimeSec(m_game.GetElapsedSec());

	// 光る板をカメラへ向けて置くので、先にカメラを決める
	m_gameView.SetupCamera(m_camera, GetAspectRatio());
	if (m_usesOverviewCamera && m_screen != AppScreen::Lobby)
	{
		// 戦いの舞台は広いので、まわりの浮き島や滝まで入るよう、高く・遠くから見る
		m_camera.SetLookAt(DirectX::XMFLOAT3(0.0f, 30.0f, -40.0f), DirectX::XMFLOAT3(0.0f, -3.0f, 0.0f));
		m_camera.SetPerspective(DirectX::XMConvertToRadians(46.0f), GetAspectRatio(), 0.5f, 400.0f);
	}
	else if (m_usesOverviewCamera)
	{
		m_camera.SetLookAt(DirectX::XMFLOAT3(0.0f, 15.5f, -16.5f), DirectX::XMFLOAT3(0.0f, 0.0f, 1.2f));
		m_camera.SetPerspective(DirectX::XMConvertToRadians(44.0f), GetAspectRatio(), 0.5f, 300.0f);
	}
	if (m_usesInspectCamera)
	{
		// モデルの確認用。望遠ぎみ（画角を狭く）にして、形がゆがまないようにする
		constexpr float INSPECT_FOV_DEG = 30.0f;
		m_camera.SetLookAt(m_inspectEye, m_inspectTarget);
		m_camera.SetPerspective(DirectX::XMConvertToRadians(INSPECT_FOV_DEG), GetAspectRatio(), 0.1f, 300.0f);
	}

	// ピントは、2体の真ん中（猫の浮いている高さ）に合わせる。カメラが敵やボスへ寄っている間は、カメラが見ている所に合わせる。
	// 映画らしさ（背景をどれだけぼかしてよいか）は、タイトルでは最大、遊んでいる最中は 0、カメラが寄っている間はその度合い
	constexpr float FOCUS_HEIGHT = 0.9f;
	const float cutsceneAmount = m_gameView.GetCutsceneAmount();
	const Vec2 middle = Vec2::Lerp(m_game.GetPlayer(0).position, m_game.GetPlayer(1).position, 0.5f);
	DirectX::XMFLOAT3 focusPoint = (cutsceneAmount > 0.5f) ? m_camera.GetTarget() : DirectX::XMFLOAT3(middle.x, FOCUS_HEIGHT, middle.y);
	if (m_usesInspectCamera)
	{
		focusPoint = m_inspectTarget;
	}
	m_world.SetFocus(focusPoint, (m_screen == AppScreen::Title) ? 1.0f : cutsceneAmount);

	// 舞台ぜんたいを遠くから見るカメラでは、まわりの浮き島や滝そのものが主役なので、背景のぼけを切る
	m_world.SetBackgroundBlurAmount(m_usesOverviewCamera ? 0.0f : 1.0f);

	// 控室は夜の庭、それ以外は夜の「月の広場」
	if (m_screen == AppScreen::Lobby)
	{
		m_lobbyScene.AddToWorld(m_world, m_camera, m_game.GetElapsedSec(), m_lobby.GetPortalProgress());
	}
	else
	{
		m_arenaScene.AddToWorld(m_world, m_camera, m_game.GetElapsedSec());
	}

	// ここから足す物（猫・敵・ボス・リング）は、毎フレーム位置が動く。舞台の置物と区別できるよう、印を付けて足す
	m_world.SetAddingDynamic(true);
	m_gameView.AddToWorld(m_game, m_world, m_camera);
	m_world.SetAddingDynamic(false);
}

void App::RenderGameFrame()
{
	BuildGameFrame();
	m_renderer.Render(m_world, m_camera);

	if (m_usesInspectCamera)
	{
		// モデルの確認用の画面では、モデルが隠れないように、画面の文字を出さない
	}
	else if (m_screen == AppScreen::Title)
	{
		GameHud::BuildTitle(m_hudImages, m_hud, m_width, m_height, m_screenElapsedSec, m_difficulty);
	}
	else if (m_screen == AppScreen::Lobby)
	{
		GameHud::BuildLobby(m_lobby, m_hud, m_width, m_height, m_screenElapsedSec, m_difficulty);
	}
	else
	{
		GameHud::Build(m_game, (m_screen == AppScreen::Tutorial) ? &m_tutorial : nullptr, m_gameView, m_camera, m_hudImages, m_hud, m_width, m_height);
	}

	// 画面を切り替えた直後は、黒い幕をかぶせてからすっと消す（急に絵が変わると目が疲れるため）
	if (m_fadeRemainingSec > 0.0f)
	{
		m_hud.AddRect(0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height),
			DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, m_fadeRemainingSec / FADE_SEC));
	}
	// 計測モードの区切り：HUD も GPU の時間に入れ、HUD を描き終えた所でフレームを閉じる（ふだんは何もしない）
	GpuProfiler& profiler = m_renderer.GetProfiler();
	profiler.Mark(m_graphics.GetContext(), "hud");
	m_hud.Render(m_graphics.GetContext(), m_renderer.GetOutput().GetRenderTargetView(), m_width, m_height);
	profiler.EndFrame(m_graphics.GetContext());
}

void App::SimulateUntil(GameState state, bool usesPilot, uint64_t holdStepCount)
{
	for (uint64_t step = 0; step < MAX_SIMULATE_STEP_COUNT && m_game.GetState() != state; step++)
	{
		GameInput input = usesPilot ? m_demoPilot.Update(m_game) : GameInput();

		// 何も操作しない場面でも、強化を選ぶ画面で止まったままにならないよう、決定を 1 フレームおきに押して先へ進める。
		// （動かない猫の間をリングが往復するだけで敵が倒れ、玉が吸い寄せられてレベルが上がる。前は、ここで止まって、
		// ゲームオーバーの場面の撮影が、強化を選ぶ画面の絵になっていた）
		if (!usesPilot && state != GameState::UpgradeChoice && m_game.GetState() == GameState::UpgradeChoice)
		{
			input.isConfirmDown = (step % 2 == 0);
		}
		StepGame(input, FIXED_STEP_US);
	}
	for (uint64_t step = 0; step < holdStepCount; step++)
	{
		StepGame(GameInput(), FIXED_STEP_US);
	}
}

void App::LogShortLivedEvents(float timeSec) const
{
	for (const GameEvent& event : m_game.GetEvents())
	{
		const char* name = nullptr;
		if (event.kind == GameEventKind::AoeExploded) { name = "aoe exploded"; }
		if (event.kind == GameEventKind::LightningStruck) { name = "lightning"; }
		if (event.kind == GameEventKind::ShockwaveBurst) { name = "shockwave"; }
		if (event.kind == GameEventKind::RingHit) { name = "ring hit"; }
		if (event.kind == GameEventKind::EnemyKilled) { name = "enemy killed"; }
		if (event.kind == GameEventKind::EnemySpawned) { name = "enemy spawned"; }
		if (event.kind == GameEventKind::PlayerHurt)
		{
			// 減った HP も出す（2 以上 = 1 つの攻撃を 2 体とも食らった、または重い攻撃。2 体同時に食らった見せ方を撮るときの目印）
			std::cout << "[capture] player hurt at " << timeSec << " sec (hp -" << event.value << ")" << std::endl;
			continue;
		}
		if (event.kind == GameEventKind::Dodged) { name = "dodged"; }
		if (event.kind == GameEventKind::LevelUp) { name = "level up"; }
		if (event.kind == GameEventKind::BossIncoming) { name = "boss incoming"; }
		if (event.kind == GameEventKind::ShardsDropped) { name = "shards dropped"; }
		if (event.kind == GameEventKind::ShardCollected) { name = "shard collected"; }
		if (event.kind == GameEventKind::FusionStarted) { name = "fusion started"; }
		if (event.kind == GameEventKind::FusionEnded) { name = "fusion ended"; }
		if (event.kind == GameEventKind::BossLanded) { name = "boss landed"; }
		if (event.kind == GameEventKind::BossStruck) { name = "boss struck"; }
		if (event.kind == GameEventKind::BossGimmickCleared) { name = "boss gimmick cleared"; }
		if (event.kind == GameEventKind::BossBroken) { name = "boss broken"; }
		if (event.kind == GameEventKind::BossDefeated) { name = "boss defeated"; }
		if (event.kind == GameEventKind::BossCastStarted)
		{
			// どの攻撃の予備動作かは番号で出す（BossAttack の並び順。1 = Punch、2 = Bite …）
			std::cout << "[capture] boss cast " << static_cast<int>(m_game.GetBoss().GetAttack()) << " at " << timeSec << " sec" << std::endl;
		}
		if (name != nullptr)
		{
			std::cout << "[capture] " << name << " at " << timeSec << " sec" << std::endl;
		}
	}
}

void App::BuildStaticFrame(const std::string& sceneName, float timeSec)
{
	m_world.Clear();
	m_world.SetTimeSec(timeSec);

	if (sceneName == "materials")
	{
		m_materialTestScene.Build(m_world, m_camera, GetAspectRatio(), timeSec);
		return;
	}

	if (sceneName == "arena_low")
	{
		// 地面に近い高さから見る。壁・柱・空の見え方を確かめる用
		m_camera.SetLookAt(DirectX::XMFLOAT3(-9.5f, 1.9f, -6.0f), DirectX::XMFLOAT3(3.0f, 0.9f, 4.0f));
		m_camera.SetPerspective(DirectX::XMConvertToRadians(48.0f), GetAspectRatio(), 0.1f, 300.0f);
	}
	else
	{
		// ゲームに近い、斜め上から見下ろすカメラ
		m_camera.SetLookAt(DirectX::XMFLOAT3(0.0f, 14.5f, -17.0f), DirectX::XMFLOAT3(0.0f, 0.0f, -0.5f));
		m_camera.SetPerspective(DirectX::XMConvertToRadians(40.0f), GetAspectRatio(), 0.1f, 300.0f);
	}
	m_arenaScene.AddToWorld(m_world, m_camera, timeSec);
}

void App::PrepareInspectScene(const std::string& sceneName, float simulateSec)
{
	// 見る相手ごとの、カメラの置き方（どの高さを見るか・どれだけ離れるか・カメラをどれだけ高くするか）
	float targetHeight = 0.85f;
	float distance = 3.4f;
	float eyeRise = 0.35f;
	Vec2 targetPosition(0.0f, 0.0f);

	// 相手の顔が向いている向き（長さ1）。カメラは、この向きを基準に回り込む
	Vec2 facing(0.0f, 1.0f);

	// 操作なしで進める回数。相手が出てきて、動きが落ち着くまで待つ
	const uint64_t stepCount = static_cast<uint64_t>(simulateSec * US_PER_SEC) / FIXED_STEP_US;

	if (sceneName.find("model_rat") == 0)
	{
		// ボスは、登場の演出（空から落ちてくる）が済むまで待ってから見る
		constexpr uint64_t BOSS_LANDED_STEP_COUNT = 300;
		m_game.StartBossFight(true);
		for (uint64_t step = 0; step < BOSS_LANDED_STEP_COUNT + stepCount; step++)
		{
			StepGame(GameInput(), FIXED_STEP_US);
		}
		const Enemy* bossEnemy = m_game.GetBossEnemy();
		if (bossEnemy != nullptr)
		{
			targetPosition = bossEnemy->GetPosition();
		}
		// 頭（冠の先まで）が画面に収まる高さと距離。ボスの頭を大きくしたときに、冠の上が切れたので、少し引いてある
		targetHeight = 2.2f;
		distance = 10.8f;
		eyeRise = 0.8f;
	}
	else if (sceneName.find("model_enemies") == 0)
	{
		// 敵 4 種類を横に並べて見る（形で見分けられるかの確認用）。敵が出ない練習用の状態に、攻撃してこない敵を置く
		constexpr float ENEMY_GAP = 2.6f;
		constexpr float ENEMY_ROW_Z = 3.0f;
		// 猫は、カメラの後ろ（広場の手前の端）に下げておく。近いと、カメラの前に入って敵が隠れる
		constexpr float CAT_ROW_Z = -9.0f;
		constexpr uint64_t ENEMIES_SETTLED_STEP_COUNT = 90;
		const EnemyKind kinds[] = { EnemyKind::Basic, EnemyKind::Tank, EnemyKind::Ranged, EnemyKind::Turret };
		const float kindCount = static_cast<float>(std::size(kinds));
		m_game.StartTutorial();
		m_game.PlacePlayers(Vec2(-1.0f, CAT_ROW_Z), Vec2(1.0f, CAT_ROW_Z));
		for (size_t i = 0; i < std::size(kinds); i++)
		{
			const float x = (static_cast<float>(i) - (kindCount - 1.0f) * 0.5f) * ENEMY_GAP;
			m_game.SpawnEnemyAt(kinds[i], Vec2(x, ENEMY_ROW_Z), true);
		}
		for (uint64_t step = 0; step < ENEMIES_SETTLED_STEP_COUNT + stepCount; step++)
		{
			StepGame(GameInput(), FIXED_STEP_US);
		}
		targetPosition = Vec2(0.0f, ENEMY_ROW_Z);
		targetHeight = 0.7f;
		distance = 9.5f;
		eyeRise = 1.4f;
	}
	else if (sceneName.find("model_enemy") == 0)
	{
		// ふつうのステージを、操作なしで進める。最初に出てきた敵を見る
		constexpr uint64_t ENEMY_SPAWNED_STEP_COUNT = 150;
		m_game.Reset();
		for (uint64_t step = 0; step < ENEMY_SPAWNED_STEP_COUNT + stepCount; step++)
		{
			StepGame(GameInput(), FIXED_STEP_US);
		}
		if (!m_game.GetEnemies().empty())
		{
			targetPosition = m_game.GetEnemies().front().GetPosition();
		}
		targetHeight = 0.45f;
		distance = 2.6f;
		eyeRise = 0.45f;
	}
	else
	{
		// 猫。敵が出ない練習用の状態で、2体を並べる。model_fusion は、そこで合体のボタンを押す
		constexpr float CAT_HALF_GAP = 0.75f;
		m_game.StartTutorial();
		m_game.PlacePlayers(Vec2(-CAT_HALF_GAP, 0.0f), Vec2(CAT_HALF_GAP, 0.0f));
		if (sceneName.find("model_fusion") == 0)
		{
			m_game.GrantShards(Game::FUSION_SHARD_COST);
			GameInput fuse;
			fuse.isFuseDown = true;
			StepGame(fuse, FIXED_STEP_US);
			targetHeight = 1.0f;
			distance = 3.0f;
		}
		constexpr uint64_t CAT_SETTLED_STEP_COUNT = 90;
		for (uint64_t step = 0; step < CAT_SETTLED_STEP_COUNT + stepCount; step++)
		{
			StepGame(GameInput(), FIXED_STEP_US);
		}
		targetPosition = Vec2::Lerp(m_game.GetPlayer(0).position, m_game.GetPlayer(1).position, 0.5f);
		facing = m_game.GetPlayer(0).facing;

		// 合体した姿は、まわりを回るリングの光が強いので、光の中にカメラが入らないよう、少し遠くから見る
		constexpr float CATS_DISTANCE = 4.2f;
		constexpr float FUSION_DISTANCE = 6.5f;
		distance = m_game.IsFused() ? FUSION_DISTANCE : CATS_DISTANCE;
	}
	m_gameView.SnapCamera();

	// 敵とボスは、猫のほうを向いている
	const Vec2 playersMiddle = Vec2::Lerp(m_game.GetPlayer(0).position, m_game.GetPlayer(1).position, 0.5f);
	if (Vec2::Distance(playersMiddle, targetPosition) > 0.01f)
	{
		facing = (playersMiddle - targetPosition).Normalized();
	}

	// 見る向き。何も付けなければ斜め前、_side なら真横、_back なら斜め後ろから
	constexpr float FRONT_ANGLE_DEG = 25.0f;
	constexpr float SIDE_ANGLE_DEG = 90.0f;
	constexpr float BACK_ANGLE_DEG = 155.0f;
	float angleDeg = FRONT_ANGLE_DEG;
	if (sceneName.find("_side") != std::string::npos) { angleDeg = SIDE_ANGLE_DEG; }
	if (sceneName.find("_back") != std::string::npos) { angleDeg = BACK_ANGLE_DEG; }
	if (sceneName.find("_top") != std::string::npos)
	{
		// 遊ぶときのカメラに近い、斜め上からの見下ろし。影絵（シルエット）で見分けられるかを確かめる用
		constexpr float TOP_EXTRA_DISTANCE = 4.0f;
		constexpr float TOP_EXTRA_RISE = 10.0f;
		angleDeg = 0.0f;
		distance += TOP_EXTRA_DISTANCE;
		eyeRise += TOP_EXTRA_RISE;
	}
	const float angleRad = DirectX::XMConvertToRadians(angleDeg);

	// 顔の向きを、角度のぶんだけ回した方向に、カメラを置く
	const float cosAngle = std::cos(angleRad);
	const float sinAngle = std::sin(angleRad);
	const Vec2 eyeDirection(facing.x * cosAngle - facing.y * sinAngle, facing.x * sinAngle + facing.y * cosAngle);
	m_inspectTarget = DirectX::XMFLOAT3(targetPosition.x, targetHeight, targetPosition.y);
	m_inspectEye = DirectX::XMFLOAT3(targetPosition.x + eyeDirection.x * distance, targetHeight + eyeRise, targetPosition.y + eyeDirection.y * distance);
	m_usesInspectCamera = true;
}

int App::RunCapture(const CommandLine& commandLine)
{
	const std::string& scene = commandLine.GetCaptureScene();
	constexpr uint64_t HOLD_STEP_COUNT = 150;

	// 時間方向のアンチエイリアス（TAA）が入のときは、最後の 32 フレームぶんを、ゲームを進めながら毎フレーム描いて、履歴をためる
	// （1枚だけ描くと履歴が無く、実際に遊んでいるときと違う絵になるため）。撮る時刻は TAA の入・切で同じ。
	// 8 フレームでは、履歴の無い 1 枚目が最後の絵に 0.9^7 ≒ 48% 残り、遊んでいるときよりざらついて写った（32 フレームなら 4% 未満）
	constexpr uint64_t CAPTURE_HISTORY_FRAME_COUNT = 32;
	const uint64_t historyFrameCount = commandLine.IsTemporalEnabled() ? CAPTURE_HISTORY_FRAME_COUNT : 1;

	// stepOnce を stepCount 回呼ぶ。最後の1回の手前の (historyFrameCount - 1) 回は、進めるたびに描く（最後の1枚は呼び出し側が描く）
	const auto stepWithHistory = [&](uint64_t stepCount, const auto& stepOnce)
	{
		for (uint64_t step = 0; step < stepCount; step++)
		{
			stepOnce(step);
			const bool isHistoryFrame = (step + historyFrameCount >= stepCount) && (step + 1 < stepCount);
			if (isHistoryFrame)
			{
				RenderGameFrame();
			}
		}
	};
	const auto stepIdle = [&](uint64_t) { StepGame(GameInput(), FIXED_STEP_US); };

	// ちらつきの計測（--flicker）の、ゲームの場面版：自動操縦で --time まで進めてから、ゲームを止めて同じ場面を描き続ける。
	// 何も動いていないので、となり合うフレームの差は全部「ちらつき」（射影のずらしの揺れ・毎フレーム変わるノイズ）。
	// キャラクターの上・キャラクターのふちの外側 1 ピクセル・動く光るものの下・それ以外、の 4 つに分けて出す
	if (commandLine.GetFlickerFrames() > 0 && IsGameScene(scene))
	{
		constexpr uint32_t FLICKER_WARM_UP_FRAME_COUNT = 32;
		constexpr float VISIBLE_FLICKER_LEVEL = 6.0f;
		constexpr float MASK_THRESHOLD = 128.0f;
		m_gameView.SetCameraMode(CameraMode::Follow);

		// 撮影モードと同じ場面にする（合体・ボス戦・強化の確認用の場面）
		if (scene == "game_fusion")
		{
			m_game.GrantShards(Game::FUSION_SHARD_COST);
		}
		if (scene == "game_boss")
		{
			m_game.StartBossFight(true);
			m_gameView.SnapCamera();
			m_renderer.ResetTemporalHistory();
		}
		if (scene == "game_powers")
		{
			GrantShowcasePowers();
		}
		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		for (uint64_t step = 0; step <= stepCount; step++)
		{
			StepGame(m_demoPilot.Update(m_game), FIXED_STEP_US);
		}

		// 分け方：0 = キャラクター（そのピクセル自身に印）、1 = キャラクターのふちの外側 1 ピクセル（まわりにだけ印）、
		// 2 = 動く光るものの下（光の印があり、まわりにキャラクターが無い。予告の面・合体の光・リングの光など）、3 = それ以外
		constexpr int GROUP_COUNT = 4;
		constexpr float GLOW_MASK_THRESHOLD = 0.0625f;	// 光の印（光の明るさ）がこれ以上なら「光の下」
		std::vector<float> previous;
		std::vector<float> current;
		std::vector<float> mask;
		std::vector<float> glowMask;
		float sums[GROUP_COUNT] = {};
		uint64_t counts[GROUP_COUNT] = {};
		uint64_t visibleCounts[GROUP_COUNT] = {};
		const uint32_t totalFrameCount = FLICKER_WARM_UP_FRAME_COUNT + commandLine.GetFlickerFrames();
		for (uint32_t frame = 0; frame < totalFrameCount; frame++)
		{
			RenderGameFrame();
			if (frame < FLICKER_WARM_UP_FRAME_COUNT)
			{
				continue;
			}
			ReadLuminance(m_graphics.GetDevice(), m_graphics.GetContext(), m_renderer.GetOutput().GetTexture(), current);
			if (mask.empty())
			{
				ReadLuminance(m_graphics.GetDevice(), m_graphics.GetContext(), m_renderer.GetDynamicMask().GetTexture(), mask);
				ReadLuminance(m_graphics.GetDevice(), m_graphics.GetContext(), m_renderer.GetGlowMask().GetTexture(), glowMask);
			}
			if (!previous.empty())
			{
				for (uint32_t y = 1; y + 1 < m_height; y++)
				{
					for (uint32_t x = 1; x + 1 < m_width; x++)
					{
						const size_t index = static_cast<size_t>(y) * m_width + x;
						bool isNearCharacter = false;
						for (int dy = -1; dy <= 1 && !isNearCharacter; dy++)
						{
							for (int dx = -1; dx <= 1 && !isNearCharacter; dx++)
							{
								isNearCharacter = mask[static_cast<size_t>(y + dy) * m_width + (x + dx)] >= MASK_THRESHOLD;
							}
						}
						int group = 3;
						if (mask[index] >= MASK_THRESHOLD) { group = 0; }
						else if (isNearCharacter) { group = 1; }
						else if (glowMask[index] >= GLOW_MASK_THRESHOLD) { group = 2; }
						const float difference = std::fabs(current[index] - previous[index]);
						sums[group] += difference;
						counts[group]++;
						visibleCounts[group] += (difference >= VISIBLE_FLICKER_LEVEL) ? 1 : 0;
					}
				}
			}
			std::swap(previous, current);
		}
		const char* groupNames[GROUP_COUNT] = { "characters", "1 px outside characters", "under moving glows", "everything else" };
		for (int group = 0; group < GROUP_COUNT; group++)
		{
			const float count = static_cast<float>(std::max<uint64_t>(counts[group], 1));
			std::cout << "[flicker] " << scene << " (game frozen) taa " << (commandLine.IsTemporalEnabled() ? "on" : "off") << ", " << groupNames[group]
				<< " (" << counts[group] / std::max<uint32_t>(commandLine.GetFlickerFrames() - 1, 1) << " px): mean luminance change "
				<< sums[group] / count << " / 255, pixels changing " << VISIBLE_FLICKER_LEVEL << "+ levels "
				<< 100.0f * static_cast<float>(visibleCounts[group]) / count << " %" << std::endl;
		}
		const int flickerMessageCount = m_graphics.ReportDebugMessages();
		std::cout << "[flicker] d3d11 warnings/errors: " << flickerMessageCount << std::endl;
		return (flickerMessageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
	}

	// ちらつきの計測（--flicker）：動かない場面で、カメラを毎フレーム決まった角度だけ横へ振る。
	// 画面の真ん中あたりは、絵がちょうど決まったピクセル数ずつ横へずれるので、前のフレームをそのぶんずらして比べれば、
	// 残る差は「物と一緒に動かない」ちらつき（画面に貼りついたノイズ・はい回るギザギザ・TAA のゆれ）になる
	if (commandLine.GetFlickerFrames() > 0)
	{
		constexpr uint32_t FLICKER_WARM_UP_FRAME_COUNT = 16;
		constexpr int SHIFT_PIXEL_OPTIONS[] = { 0, 1, 3 };
		constexpr float CENTER_REGION_RATIO = 0.4f;		// 比べるのは、画面の真ん中の、縦横この割合の範囲（端ほど、ずれる量が均一でなくなるため）
		constexpr float VISIBLE_FLICKER_LEVEL = 6.0f;	// 明るさ（0～255）の差がこれ以上なら、目に見えるちらつきとして数える
		constexpr float HEATMAP_GAIN = 16.0f;			// ちらつきの画像で、差を何倍の明るさで描くか
		std::vector<uint8_t> heatmap(static_cast<size_t>(m_width) * m_height * 4, 0);

		BuildStaticFrame(scene, commandLine.GetSimulateSec());
		const DirectX::XMFLOAT3 eye = m_camera.GetPosition();
		const DirectX::XMFLOAT3 target = m_camera.GetTarget();
		DirectX::XMFLOAT4X4 projection;
		DirectX::XMStoreFloat4x4(&projection, m_camera.GetUnjitteredProjectionMatrix());
		const float focalPixels = projection._22 * static_cast<float>(m_height) * 0.5f;
		const DirectX::XMVECTOR eyeVector = DirectX::XMLoadFloat3(&eye);
		const DirectX::XMVECTOR forward = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&target), eyeVector);

		const uint32_t left = static_cast<uint32_t>(m_width * (0.5f - CENTER_REGION_RATIO * 0.5f));
		const uint32_t right = static_cast<uint32_t>(m_width * (0.5f + CENTER_REGION_RATIO * 0.5f));
		const uint32_t top = static_cast<uint32_t>(m_height * (0.5f - CENTER_REGION_RATIO * 0.5f));
		const uint32_t bottom = static_cast<uint32_t>(m_height * (0.5f + CENTER_REGION_RATIO * 0.5f));
		for (const int shiftPixels : SHIFT_PIXEL_OPTIONS)
		{
			m_renderer.ResetTemporalHistory();
			const float stepRad = std::atan(static_cast<float>(shiftPixels) / focalPixels);
			std::vector<float> previous;
			std::vector<float> current;
			float differenceSum = 0.0f;
			uint64_t sampleCount = 0;
			uint64_t visibleCount = 0;
			const uint32_t totalFrameCount = FLICKER_WARM_UP_FRAME_COUNT + commandLine.GetFlickerFrames();
			for (uint32_t frame = 0; frame < totalFrameCount; frame++)
			{
				// 右へ回すと、景色は画面の左へずれる（今の x の所に、前のフレームの x + ずれ の所が来る）
				const DirectX::XMMATRIX yaw = DirectX::XMMatrixRotationY(stepRad * static_cast<float>(frame));
				DirectX::XMFLOAT3 turnedTarget;
				DirectX::XMStoreFloat3(&turnedTarget, DirectX::XMVectorAdd(eyeVector, DirectX::XMVector3TransformNormal(forward, yaw)));
				m_camera.SetLookAt(eye, turnedTarget);
				m_renderer.Render(m_world, m_camera);
				if (frame < FLICKER_WARM_UP_FRAME_COUNT)
				{
					continue;
				}
				ReadLuminance(m_graphics.GetDevice(), m_graphics.GetContext(), m_renderer.GetOutput().GetTexture(), current);
				if (!previous.empty())
				{
					std::fill(heatmap.begin(), heatmap.end(), static_cast<uint8_t>(0));
					for (uint32_t y = top; y < bottom; y++)
					{
						for (uint32_t x = left; x < right; x++)
						{
							const float difference = std::fabs(current[static_cast<size_t>(y) * m_width + x] - previous[static_cast<size_t>(y) * m_width + x + shiftPixels]);
							differenceSum += difference;
							visibleCount += (difference >= VISIBLE_FLICKER_LEVEL) ? 1 : 0;
							sampleCount++;

							// 差を HEATMAP_GAIN 倍した明るさで、どこがちらついているかを画像にする（最後のフレームのぶんが残る）
							const uint8_t level = static_cast<uint8_t>(std::fmin(difference * HEATMAP_GAIN, 255.0f));
							uint8_t* texel = &heatmap[(static_cast<size_t>(y) * m_width + x) * 4];
							texel[0] = texel[1] = texel[2] = level;
							texel[3] = 255;
						}
					}
				}
				std::swap(previous, current);
			}
			const float averageDifference = (sampleCount > 0) ? differenceSum / static_cast<float>(sampleCount) : 0.0f;
			const float visiblePercent = (sampleCount > 0) ? 100.0f * static_cast<float>(visibleCount) / static_cast<float>(sampleCount) : 0.0f;
			std::cout << "[flicker] " << scene << " taa " << (commandLine.IsTemporalEnabled() ? "on" : "off") << ", pan " << shiftPixels
				<< " px/frame: mean luminance change " << averageDifference << " / 255, pixels changing " << VISIBLE_FLICKER_LEVEL
				<< "+ levels " << visiblePercent << " %" << std::endl;

			// どこがちらついているかの画像を、--out の名前の後ろに _pan<ずれ> を付けて保存する
			std::string heatmapPath = commandLine.GetOutputPath();
			const size_t extension = heatmapPath.rfind(".png");
			heatmapPath.insert((extension == std::string::npos) ? heatmapPath.size() : extension, "_pan" + std::to_string(shiftPixels));
			PngWriter::Save(heatmapPath, m_width, m_height, heatmap);
		}
		const int flickerMessageCount = m_graphics.ReportDebugMessages();
		std::cout << "[flicker] d3d11 warnings/errors: " << flickerMessageCount << std::endl;
		return (flickerMessageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
	}

	if (scene == "game_upgrade")
	{
		SimulateUntil(GameState::UpgradeChoice, true, HOLD_STEP_COUNT - CAPTURE_HISTORY_FRAME_COUNT);
		stepWithHistory(CAPTURE_HISTORY_FRAME_COUNT, stepIdle);
		RenderGameFrame();
	}
	else if (scene == "game_over")
	{
		SimulateUntil(GameState::GameOver, false, HOLD_STEP_COUNT - CAPTURE_HISTORY_FRAME_COUNT);
		stepWithHistory(CAPTURE_HISTORY_FRAME_COUNT, stepIdle);
		RenderGameFrame();
	}
	else if (scene == "game_clear")
	{
		// クリアの板の確認用（前は撮る場面が無くて、クリアの板を誰も絵で見ていなかった）。
		// ボットの検査と同じ「上手な腕前」に、広場の最初からボスを倒す所まで遊ばせる。スキルを選んで 8 個そろえるので、
		// かかった時間・組んだスキルの並んだ、本物の結果の板になる。
		// HP が減らない設定にして、必ずクリアまで進める（いつもの自動操縦は、400 秒かけてもボスを倒せなかった）
		constexpr int CLEAR_BOT_SKILL_INDEX = BotPlayer::SKILL_COUNT - 1;	// 腕前の表の最後 = いちばん上手
		constexpr uint32_t CLEAR_BOT_SEED = 1;
		constexpr uint64_t CLEAR_MAX_STEP_COUNT = 60 * 900;	// ここまでにクリアしなければ、あきらめてそのまま撮る（ボットの検査の時間切れと同じ 900 秒）
		const float stepSec = static_cast<float>(FIXED_STEP_US) / US_PER_SEC;
		m_game.SetInvincible(true);
		m_gameView.SetCameraMode(CameraMode::Follow);
		BotPlayer bot(BotPlayer::GetSkill(CLEAR_BOT_SKILL_INDEX), CLEAR_BOT_SEED);
		for (uint64_t step = 0; step < CLEAR_MAX_STEP_COUNT && m_game.GetState() != GameState::Cleared; step++)
		{
			StepGame(bot.MakeInput(m_game, stepSec), FIXED_STEP_US);
		}
		std::cout << "[capture] game_clear: " << ((m_game.GetState() == GameState::Cleared) ? "cleared" : "NOT cleared")
			<< " at " << m_game.GetElapsedSec() << " sec, level " << m_game.GetLevel() << ", score " << m_game.GetScore() << std::endl;

		// 板と 2 つの札が出そろうまで待ってから撮る（ゲームオーバーの場面と同じ待ち方）
		for (uint64_t step = 0; step < HOLD_STEP_COUNT - CAPTURE_HISTORY_FRAME_COUNT; step++)
		{
			StepGame(GameInput(), FIXED_STEP_US);
		}
		stepWithHistory(CAPTURE_HISTORY_FRAME_COUNT, stepIdle);
		RenderGameFrame();
	}
	else if (scene == "game_boss_over" || scene == "game_boss_retry" || scene == "game_boss_over_skills")
	{
		// ボス戦で、何も操作せずに倒れた所。game_boss_retry は、そこから「もう一度」を押して少し進めた所まで撮る
		m_game.StartBossFight(false);
		if (scene == "game_boss_over_skills")
		{
			// 結果の板で、スキルの記号の列がいちばん長いとき（選べる 7 種類を全部持っている）の収まり方を確かめる用。
			// 結びの糸は、選ぶ画面に出ない（外したまま）ので、持たせない
			for (int kind = 0; kind < static_cast<int>(UpgradeKind::Count); kind++)
			{
				if (static_cast<UpgradeKind>(kind) != UpgradeKind::BindingThread)
				{
					m_game.GrantUpgrade(static_cast<UpgradeKind>(kind));
				}
			}
		}
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();
		const bool isRetry = (scene == "game_boss_retry");
		SimulateUntil(GameState::GameOver, false, isRetry ? HOLD_STEP_COUNT : HOLD_STEP_COUNT - CAPTURE_HISTORY_FRAME_COUNT);
		if (!isRetry)
		{
			stepWithHistory(CAPTURE_HISTORY_FRAME_COUNT, stepIdle);
		}
		else
		{
			GameInput retry;
			retry.isRetryPressed = true;
			StepGame(retry, FIXED_STEP_US);
			stepWithHistory(HOLD_STEP_COUNT, stepIdle);
			const Enemy* bossEnemy = m_game.GetBossEnemy();
			std::cout << "[capture] after retry: playing " << ((m_game.GetState() == GameState::Playing) ? "yes" : "no")
				<< ", boss fight " << (m_game.IsBossStage() ? "yes" : "no") << ", level " << m_game.GetLevel() << ", party hp " << m_game.GetPartyHp() << " / " << m_game.GetPartyMaxHp()
				<< ", boss hp " << ((bossEnemy != nullptr) ? bossEnemy->GetHp() : -1) << std::endl;
		}
		RenderGameFrame();
	}
	else if (scene == "lobby" || scene == "lobby_wide" || scene == "lobby_portal")
	{
		StartLobby();
		m_fadeRemainingSec = 0.0f;
		m_usesOverviewCamera = (scene == "lobby_wide");
		if (scene == "lobby_portal")
		{
			// 2体をポータルの前に立たせて、出発の少し前（進み具合が 6 割くらい）まで進める
			m_game.PlacePlayers(Vec2(Lobby::PORTAL_X - 0.9f, Lobby::PORTAL_Z), Vec2(Lobby::PORTAL_X + 0.9f, Lobby::PORTAL_Z));
			m_gameView.SnapCamera();
			m_renderer.ResetTemporalHistory();
			constexpr uint64_t PORTAL_STEP_COUNT = 58;
			stepWithHistory(PORTAL_STEP_COUNT, [&](uint64_t) { StepScreen(GameInput(), FIXED_STEP_US); });
		}
		else
		{
			const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
			stepWithHistory(stepCount + 1, [&](uint64_t) { StepScreen(m_demoPilot.Update(m_game), FIXED_STEP_US); });
		}
		RenderGameFrame();
	}
	else if (scene == "game_bullets")
	{
		// 敵の弾の見た目の確認用。自動操縦だと、弾を撃つ敵を撃たせる前に倒してしまうので、
		// 練習用の状態（HP が減らない・敵は勝手に出ない）で、弾を撃つ敵を猫のまわりに並べ、猫は何もしないで撃たせ続ける。
		// 猫は動かないので、リングは 2 体の間だけを往復し、まわりの敵には当たらない
		constexpr int SHOOTER_COUNT = 10;
		constexpr float SHOOTER_RING_RADIUS = 6.5f;			// 敵を並べる円の半径（敵が保ちたい距離 5.5 m より少し外。寄ってきながら撃つ）
		constexpr float SHOOTER_SPAWN_INTERVAL_SEC = 0.18f;	// 1 体ずつ出す間隔。同時に出すと、撃つ間隔（1.8 秒）がそろって一斉に撃つため
		constexpr float FULL_TURN_RAD = 6.2831853f;
		m_game.StartTutorial();
		m_gameView.SetCameraMode(CameraMode::Follow);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();

		const uint64_t spawnIntervalSteps = static_cast<uint64_t>(SHOOTER_SPAWN_INTERVAL_SEC * US_PER_SEC) / FIXED_STEP_US;
		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t step)
		{
			// 決まった間隔ごとに 1 体ずつ、円の上の違う角度に出す
			const bool isSpawnStep = (spawnIntervalSteps > 0) && (step % spawnIntervalSteps == 0) && (step / spawnIntervalSteps < SHOOTER_COUNT);
			if (isSpawnStep)
			{
				const float angleRad = FULL_TURN_RAD * static_cast<float>(step / spawnIntervalSteps) / static_cast<float>(SHOOTER_COUNT);
				m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(std::cos(angleRad) * SHOOTER_RING_RADIUS, std::sin(angleRad) * SHOOTER_RING_RADIUS), false);
			}
			StepGame(GameInput(), FIXED_STEP_US);
			LogShortLivedEvents(static_cast<float>(step * FIXED_STEP_US) / US_PER_SEC);
		});

		// 撮った瞬間に、敵の弾が何発飛んでいるか
		int enemyBulletCount = 0;
		for (const Bullet& bullet : m_game.GetBullets())
		{
			enemyBulletCount += bullet.isEnemyBullet ? 1 : 0;
		}
		std::cout << "[capture] enemy bullets in flight: " << enemyBulletCount << std::endl;
		RenderGameFrame();
	}
	else if (scene == "game_pinch")
	{
		// 「はさむと撃てない」と、撃つ前の「構え」の見た目の確認用。練習用の状態（HP が減らない・敵は勝手に出ない）で、猫は動かさない。
		// 弾を撃つ敵を、2 体を結ぶ線のすぐ横（はさまれて撃てない）に 2 体、線から離れた所（構えて撃つ）に 3 体置く。
		// 線のすぐ横の 2 体は、リングが届かない所（リングの半径 + 敵の半径 より外）に置くので、倒されずに残る
		constexpr float CAT_HALF_GAP = 5.5f;			// 2 体の間の半分。敵が保ちたい距離（5.5 m）と同じにして、真ん中の敵がその場に居続けるようにする
		constexpr float PINCHED_OFFSET = 1.2f;			// 線からの距離。はさまれる範囲（1.5 m）の中で、リングが当たらない（0.84 m より外）所
		constexpr float FREE_OFFSET = 6.0f;				// 線から離れた敵を置く距離
		m_game.StartTutorial();
		m_game.PlacePlayers(Vec2(-CAT_HALF_GAP, 0.0f), Vec2(CAT_HALF_GAP, 0.0f));
		m_gameView.SetCameraMode(CameraMode::Follow);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();
		m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(0.0f, PINCHED_OFFSET), false);
		m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(0.0f, -PINCHED_OFFSET), false);
		m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(-3.0f, FREE_OFFSET), false);
		m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(3.0f, FREE_OFFSET), false);
		m_game.SpawnEnemyAt(EnemyKind::Ranged, Vec2(0.0f, -FREE_OFFSET), false);

		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t step)
		{
			StepGame(GameInput(), FIXED_STEP_US);
			LogShortLivedEvents(static_cast<float>(step * FIXED_STEP_US) / US_PER_SEC);
		});

		// 撮った瞬間に、撃てない敵・構えている敵が何体いるか
		int pinchedCount = 0;
		int aimingCount = 0;
		for (const Enemy& enemy : m_game.GetEnemies())
		{
			pinchedCount += enemy.IsPressed() ? 1 : 0;
			aimingCount += (enemy.GetAimProgress() > 0.0f) ? 1 : 0;
		}
		std::cout << "[capture] pinched enemies: " << pinchedCount << ", aiming enemies: " << aimingCount << std::endl;
		RenderGameFrame();
	}
	else if (scene.rfind("game_attack_", 0) == 0)
	{
		// 敵の攻撃の動き（ため → 攻撃 → 余韻）を確かめる用。練習用の状態（HP が減らない・敵は勝手に出ない）で、猫は動かさない。
		// 名前の後ろで種類を選ぶ（game_attack_basic / _tank / _ranged / _turret）。その種類の敵を 1 体だけ出す。
		// 近づく敵（basic・tank）は、画面の左から左の猫へ寄って来て、猫の左どなりで攻撃をくり返す（猫の奥から来ると、猫に隠れて見えない）。
		// リングに当たって倒れたら、同じ所からまた 1 体出す（何回でも攻撃を見られる）。
		// 弾を撃つ敵と置き物の敵は、2 体を結ぶ線から離して奥に置くので、リングに当たらず、撃ち続ける
		constexpr float CAT_HALF_GAP = 1.6f;
		constexpr float MELEE_SPAWN_X = -5.2f;
		EnemyKind kind = EnemyKind::Basic;
		Vec2 spawnPosition(MELEE_SPAWN_X, 0.0f);
		if (scene == "game_attack_tank")
		{
			kind = EnemyKind::Tank;
		}
		else if (scene == "game_attack_ranged")
		{
			// 敵が保ちたい距離（5.5 m）の所に置く。線から離れているので、はさまれない
			kind = EnemyKind::Ranged;
			spawnPosition = Vec2(0.0f, 5.5f);
		}
		else if (scene == "game_attack_turret")
		{
			kind = EnemyKind::Turret;
			spawnPosition = Vec2(0.0f, 4.5f);
		}
		m_game.StartTutorial();
		m_game.PlacePlayers(Vec2(-CAT_HALF_GAP, 0.0f), Vec2(CAT_HALF_GAP, 0.0f));
		m_gameView.SetCameraMode(CameraMode::Follow);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();

		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t step)
		{
			// その種類の生きている敵がいなければ、出す（最初の 1 体と、倒れた後の次の 1 体）
			bool hasEnemy = false;
			for (const Enemy& enemy : m_game.GetEnemies())
			{
				hasEnemy = hasEnemy || (enemy.GetKind() == kind && !enemy.IsDying());
			}
			if (!hasEnemy)
			{
				m_game.SpawnEnemyAt(kind, spawnPosition, false);
			}
			StepGame(GameInput(), FIXED_STEP_US);
			LogShortLivedEvents(static_cast<float>(step * FIXED_STEP_US) / US_PER_SEC);
		});
		RenderGameFrame();
	}
	else if (scene == "game_turret" || scene == "game_double_hurt" || scene == "game_double_hurt_hp")
	{
		// 置き物の敵（固定砲台）の砲弾の見た目の確認用。練習用の状態（HP が減らない・敵は勝手に出ない）で、猫は動かさない。
		// 砲台を 2 体、猫から離して置く。砲台は 2 体の真ん中をねらうので、猫の間に予告円が出て、そこへ砲弾が飛んで来る
		// game_double_hurt は、2 体を予告円（半径 1.8 m）の中に寄せて置く。1 つの爆発を 2 体とも食らうので、
		// 「2 体が同時に食らった」ときの見せ方（2 体とも のけぞる・ふちの赤が濃い）を撮れる（記録に player hurt … (hp -2) と出る）
		constexpr float CAT_HALF_GAP = 2.5f;
		constexpr float CAT_HALF_GAP_DOUBLE_HURT = 1.0f;
		// game_double_hurt_hp は、同じ置き方で、練習用の状態にしない（HP が本当に 2 減る。敵もふつうに出る）。
		// HP の板で「減った 2 マスが光る」所を撮れる（練習用の状態では HP が減らないので、マスは光らない）
		const bool isCatsClose = (scene != "game_turret");
		const float catHalfGap = isCatsClose ? CAT_HALF_GAP_DOUBLE_HURT : CAT_HALF_GAP;
		if (scene != "game_double_hurt_hp")
		{
			m_game.StartTutorial();
		}
		m_game.PlacePlayers(Vec2(-catHalfGap, 0.0f), Vec2(catHalfGap, 0.0f));
		m_gameView.SetCameraMode(CameraMode::Follow);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();
		m_game.SpawnEnemyAt(EnemyKind::Turret, Vec2(0.5f, 6.5f), false);
		m_game.SpawnEnemyAt(EnemyKind::Turret, Vec2(-6.5f, -3.0f), false);

		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t step)
		{
			StepGame(GameInput(), FIXED_STEP_US);
			LogShortLivedEvents(static_cast<float>(step * FIXED_STEP_US) / US_PER_SEC);
		});
		std::cout << "[capture] aoe warnings on screen: " << m_game.GetAoeWarnings().size() << std::endl;
		RenderGameFrame();
	}
	else if (scene == "game_orbs")
	{
		// 経験値の玉・回復の玉の見た目の確認用。練習用の状態（HP が減らない・敵は勝手に出ない）で、猫のまわりに玉を並べ、猫は動かさない。
		// 猫から ORB_ATTRACT_RADIUS より離して置くので、吸い寄せられずに残る。-Time 8 くらいで、消える前の点滅になる
		constexpr int ORB_COUNT = 9;
		constexpr float ORB_RING_RADIUS = 3.2f;
		constexpr float FULL_TURN_RAD = 6.2831853f;
		m_game.StartTutorial();
		m_gameView.SetCameraMode(CameraMode::Follow);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();
		for (int i = 0; i < ORB_COUNT; i++)
		{
			// 3 個に 1 個は回復の玉。経験値の玉は 1・2・3 を混ぜる（大きさの違いを見る）
			const float angleRad = FULL_TURN_RAD * static_cast<float>(i) / static_cast<float>(ORB_COUNT);
			const bool isHeal = (i % 3 == 2);
			m_game.SpawnOrbAt(Vec2(std::cos(angleRad) * ORB_RING_RADIUS, std::sin(angleRad) * ORB_RING_RADIUS), isHeal ? 1 : 1 + i % 3, isHeal);
		}
		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, stepIdle);
		RenderGameFrame();
	}
	else if (scene == "game_fusion_front")
	{
		// 合体した姿を、正面の低い位置から見る（顔と色分けの確認用）。敵が出ない練習用の状態で、合体のボタンだけを押す
		m_game.StartTutorial();
		m_game.GrantShards(Game::FUSION_SHARD_COST);
		m_gameView.SetCameraMode(CameraMode::Title);
		m_gameView.SnapCamera();
		m_renderer.ResetTemporalHistory();
		GameInput fuse;
		fuse.isFuseDown = true;
		StepGame(fuse, FIXED_STEP_US);
		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount, stepIdle);
		RenderGameFrame();
	}
	else if (scene == "title" || scene == "tutorial")
	{
		// タイトルは何も操作せず、チュートリアルは自動操縦で、指定された秒数だけ進めてから撮る
		if (scene == "title") { ShowTitle(); }
		else { StartTutorial(); }
		m_fadeRemainingSec = 0.0f;

		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t) { StepScreen(m_demoPilot.Update(m_game), FIXED_STEP_US); });
		RenderGameFrame();
	}
	else if (scene.rfind("model_", 0) == 0)
	{
		// モデルを近くで見る場面は、準備の中でゲームを進めきっているので、同じ場面を何回か描いて履歴をためる
		PrepareInspectScene(scene, commandLine.GetSimulateSec());
		for (uint64_t frame = 0; frame < historyFrameCount; frame++)
		{
			RenderGameFrame();
		}
	}
	else if (IsGameScene(scene))
	{
		const bool isCloseUp = (scene == "game_close" || scene == "game_fusion_close");
		m_usesOverviewCamera = (scene == "game_wide");
		m_gameView.SetCameraMode(isCloseUp ? CameraMode::CloseUp : CameraMode::Follow);

		// 自動操縦は攻撃をよけないので、広場が 4 分続くようになってから、2 分もたずに倒れていた。
		// HP が減らない設定にして、広場の後半（-Time 120 / 200）とボスが来る所まで撮れるようにする（ボス戦の撮影と同じ設定）
		m_game.SetInvincible(true);

		// 合体した姿の確認用。かけらを持たせておくと、自動操縦がすぐに合体のボタンを押す
		if (scene == "game_fusion" || scene == "game_fusion_close")
		{
			m_game.GrantShards(Game::FUSION_SHARD_COST);
		}

		// ボス戦の確認用。自動操縦は攻撃をよけないので、HP が減らない設定にして最後まで撮れるようにする
		if (scene == "game_boss")
		{
			m_game.StartBossFight(true);
			m_gameView.SnapCamera();
			m_renderer.ResetTemporalHistory();
		}

		// スキル（はさみ雷・衝撃波など）の見た目を確かめる画面では、最初から持たせておく
		if (scene == "game_powers")
		{
			GrantShowcasePowers();
		}

		// 自動操縦で、指定された秒数だけ遊ばせてから撮る
		const uint64_t stepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
		stepWithHistory(stepCount + 1, [&](uint64_t step)
		{
			StepGame(m_demoPilot.Update(m_game), FIXED_STEP_US);
			LogShortLivedEvents(static_cast<float>(step * FIXED_STEP_US) / US_PER_SEC);
		});
		RenderGameFrame();
	}
	else
	{
		// 動かない場面（arena_low・materials など）は、同じ場面を何回か描いて履歴をためる
		BuildStaticFrame(scene, commandLine.GetSimulateSec());
		for (uint64_t frame = 0; frame < historyFrameCount; frame++)
		{
			m_renderer.Render(m_world, m_camera);
		}
	}

	// 模様そのものを確かめたいときは、焼き込んだテクスチャをそのまま保存する
	const RenderTexture* image = &m_renderer.GetOutput();
	if (scene == "floorA") { image = &m_textureBaker.GetFloorA(); }
	if (scene == "floorB") { image = &m_textureBaker.GetFloorB(); }
	if (scene == "wallA") { image = &m_textureBaker.GetWallA(); }
	if (scene == "wallB") { image = &m_textureBaker.GetWallB(); }

	const bool isSaved = ScreenCapture::SaveToPng(m_graphics.GetDevice(), m_graphics.GetContext(), *image, commandLine.GetOutputPath());
	const int messageCount = m_graphics.ReportDebugMessages();
	// 遊ぶときのカメラの場面では、寄り引きを数字でも確かめられるよう、カメラの距離・猫の画面上の大きさ・画面の外にいる脅威の数を出す
	if (scene.rfind("game", 0) == 0 && !m_usesInspectCamera && !m_usesOverviewCamera)
	{
		std::cout << "[capture] " << m_gameView.GetCameraReport(m_game, m_camera, static_cast<int>(m_height)) << std::endl;
	}
	std::cout << "[capture] " << (isSaved ? "saved " : "FAILED to save ") << commandLine.GetOutputPath()
		<< "  (d3d11 warnings/errors: " << messageCount << ", shader errors: " << (m_shaders.HasErrors() ? "yes" : "no")
		<< ", shader warnings: " << m_shaders.GetWarningCount()
		<< ", draw items: " << m_world.GetDrawItems().size() << ", lights: " << m_world.GetPointLights().size()
		<< ", late shader compiles: " << m_shaders.GetLateCompileCount() << ")" << std::endl;

	if (!isSaved || m_shaders.HasErrors())
	{
		return EXIT_INITIALIZE_FAILED;
	}
	return (messageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
}

int App::RunBenchmark(const CommandLine& commandLine)
{
	// GPU は「描け」と頼まれた後も裏で作業を続けるので、頼んだ時点の時間を測っても意味がない。
	// フレームごとに「ここまで終わったら知らせて」という目印を置き、FRAMES_IN_FLIGHT - 1 フレーム前の目印が済むまで待つ。
	// 毎フレーム自分の目印まで待つと、CPU と GPU が交互にしか動けず、1フレームの時間が「CPU の時間 + GPU の時間」になってしまう。
	// 本物の画面（スワップチェーン）も、CPU が GPU より数フレーム先まで進めるので、それに合わせる（DXGI の既定は 3 フレーム）
	constexpr uint32_t FRAMES_IN_FLIGHT = 3;
	D3D11_QUERY_DESC queryDescription{};
	queryDescription.Query = D3D11_QUERY_EVENT;
	Microsoft::WRL::ComPtr<ID3D11Query> finishedQueries[FRAMES_IN_FLIGHT];
	for (Microsoft::WRL::ComPtr<ID3D11Query>& query : finishedQueries)
	{
		if (FAILED(m_graphics.GetDevice()->CreateQuery(&queryDescription, &query)))
		{
			return EXIT_INITIALIZE_FAILED;
		}
	}

	ID3D11DeviceContext* context = m_graphics.GetContext();
	constexpr uint32_t WARM_UP_FRAME_COUNT = 10;
	FrameTimer timer;
	timer.SetLogEnabled(false);

	// --capture lobby と一緒に指定されたら、控室で測る
	if (commandLine.GetCaptureScene() == "lobby")
	{
		StartLobby();
	}

	// --capture game_boss と一緒に指定されたら、ボス戦で測る
	if (commandLine.GetCaptureScene() == "game_boss")
	{
		m_game.StartBossFight(true);
		m_gameView.SnapCamera();
	}

	// 自動操縦が途中で倒れると、ゲームオーバーの画面を測ってしまうので、HP が減らない設定にする（広場が 4 分続くようになったため）
	if (commandLine.GetCaptureScene() != "lobby")
	{
		m_game.SetInvincible(true);
	}

	// ゲームを少し進めて、敵や弾が出そろった重い場面から測り始める
	const uint64_t preRollStepCount = static_cast<uint64_t>(commandLine.GetSimulateSec() * US_PER_SEC) / FIXED_STEP_US;
	for (uint64_t step = 0; step < preRollStepCount; step++)
	{
		StepGame(m_demoPilot.Update(m_game), FIXED_STEP_US);
	}

	uint64_t worstTotalUs = 0;
	uint64_t worstStepUs = 0;
	uint64_t worstSubmitUs = 0;
	uint64_t worstGpuWaitUs = 0;
	uint32_t worstFrame = 0;
	size_t worstEventCount = 0;

	// 60fps の予算を超えたフレームの数。いちばん遅い1フレームだけを見ると、ほかのアプリが一瞬 GPU を使っただけでも
	// 「遅い」と出てしまう。何フレーム超えたかも数えておけば、たまたまの1回なのか、いつも遅いのかを見分けられる
	uint32_t overBudgetCount = 0;

	// 予算を超えたフレームの番号と内訳（最初の何回かだけ覚える）。毎回同じ番号で超えるなら、その場面の何かが重い。
	// 毎回ちがう番号なら、ほかのアプリなど、このゲームの外の原因
	//
	// 1フレームの時間は「フレーム N の CPU の時間 + N−2 の目印の待ち時間」なので、待ちが長いときに GPU が遅かったのは N−2 の中身。
	// そこで、描いたフレームの中身（描くもの・粒・出来事の数と、GPU の計測の通し番号）を FRAMES_IN_FLIGHT 個の入れ物に順に入れておき、
	// 目印が済んだフレーム（N−2）の中身と、そのフレームの GPU の時間（区切りの合計）・時計が狂ったかを出す。
	// 「GPU の時間はふつうなのに待ちだけ長い」ならゲームの外（ほかのアプリとの取り合いなど）、「GPU の時間そのものが長い」ならフレームの中が原因
	struct FrameContents
	{
		uint32_t frame = 0;
		uint64_t gpuSerial = 0;
		size_t drawItemCount = 0;
		size_t particleCount = 0;
		size_t eventCount = 0;
	};
	FrameContents inFlightFrames[FRAMES_IN_FLIGHT];

	struct SlowFrame
	{
		uint32_t frame;
		uint64_t submitUs;
		uint64_t gpuWaitUs;
		FrameContents finished;		// 目印が済んだ（GPU が終えた）フレームの中身
		bool hasGpuTime;
		uint64_t gpuUs;
		bool isDisjoint;
		uint64_t gapUs;		// その 1 つ前のフレームの終わりから、GPU が止まっていた時間
		bool hasGap;
	};
	constexpr size_t MAX_SLOW_FRAME_LOG_COUNT = 16;
	std::vector<SlowFrame> slowFrames;

	// 内訳の合計（平均を出すため）。いちばん遅い1フレームは、ほかのアプリの影響を受けやすいので、平均も見る
	uint64_t totalStepUs = 0;
	uint64_t totalSubmitUs = 0;
	uint64_t totalGpuWaitUs = 0;

	const uint32_t frameCount = commandLine.GetBenchmarkFrames();
	for (uint32_t frame = 0; frame < frameCount + WARM_UP_FRAME_COUNT; frame++)
	{
		// 最初の数フレームはシェーダーの準備などで遅いので、測り始める前に捨てる
		if (frame == WARM_UP_FRAME_COUNT)
		{
			timer = FrameTimer();
			timer.SetLogEnabled(false);

			// ここから、描く手順の区切りごとの GPU の時間も測る
			m_renderer.GetProfiler().SetEnabled(true);
			m_renderer.GetProfiler().ResetTotals();
			// 起動のときに先に作った文字の画像は数えない（測りたいのは、遊んでいる最中に作り直した数）
			m_hud.ResetTextStats();
		}

		const uint64_t frameStartUs = FrameTimer::GetNowUs();
		StepGame(m_demoPilot.Update(m_game), FIXED_STEP_US);
		const uint64_t steppedUs = FrameTimer::GetNowUs();
		RenderGameFrame();
		const uint64_t submittedUs = FrameTimer::GetNowUs();

		// 今のフレームの中身を、入れ物に覚えておく（GPU がこのフレームを終えるのは、2 フレーム後に分かる）
		inFlightFrames[frame % FRAMES_IN_FLIGHT] = FrameContents{ frame, m_renderer.GetProfiler().GetCurrentFrameSerial(),
			m_world.GetDrawItems().size(), m_world.GetParticles().size(), m_game.GetEvents().size() };

		// 今のフレームの目印を置き、いちばん古い目印（FRAMES_IN_FLIGHT - 1 フレーム前）が済むまで待つ
		context->End(finishedQueries[frame % FRAMES_IN_FLIGHT].Get());
		const bool hasFinishedFrame = (frame + 1 >= FRAMES_IN_FLIGHT);
		if (hasFinishedFrame)
		{
			ID3D11Query* oldestQuery = finishedQueries[(frame + 1) % FRAMES_IN_FLIGHT].Get();
			BOOL isFinished = FALSE;
			while (context->GetData(oldestQuery, &isFinished, sizeof(isFinished), 0) != S_OK)
			{
			}
		}
		const uint64_t finishedUs = FrameTimer::GetNowUs();
		timer.Tick();

		if (frame >= WARM_UP_FRAME_COUNT && finishedUs - frameStartUs > TARGET_FRAME_US)
		{
			overBudgetCount++;
			if (slowFrames.size() < MAX_SLOW_FRAME_LOG_COUNT && hasFinishedFrame)
			{
				// 待っていたのは、目印が済んだフレーム（N−2）。その中身と GPU の時間を出す
				const FrameContents& finished = inFlightFrames[(frame + 1) % FRAMES_IN_FLIGHT];
				SlowFrame slow{ frame - WARM_UP_FRAME_COUNT, submittedUs - steppedUs, finishedUs - submittedUs, finished, false, 0, false, 0, false };
				slow.hasGpuTime = m_renderer.GetProfiler().ReadFrameResult(context, finished.gpuSerial, slow.gpuUs, slow.isDisjoint, slow.gapUs, slow.hasGap);
				slowFrames.push_back(slow);
			}
		}
		if (frame >= WARM_UP_FRAME_COUNT)
		{
			totalStepUs += steppedUs - frameStartUs;
			totalSubmitUs += submittedUs - steppedUs;
			totalGpuWaitUs += finishedUs - submittedUs;
		}

		// いちばん遅かったフレームについて、どこに時間がかかったかの内訳を覚えておく
		if (frame >= WARM_UP_FRAME_COUNT && finishedUs - frameStartUs > worstTotalUs)
		{
			worstTotalUs = finishedUs - frameStartUs;
			worstFrame = frame - WARM_UP_FRAME_COUNT;
			worstStepUs = steppedUs - frameStartUs;
			worstSubmitUs = submittedUs - steppedUs;
			worstGpuWaitUs = finishedUs - submittedUs;
			worstEventCount = m_game.GetEvents().size();
		}
	}

	// まだ読んでいない GPU の区切りの時間を、最後に読み切る
	m_renderer.GetProfiler().Flush(context);

	const int messageCount = m_graphics.ReportDebugMessages();
	const uint64_t averageUs = timer.GetAverageFrameUs();
	const uint64_t worstUs = timer.GetWorstFrameUs();
	std::cout << "[benchmark] " << frameCount << " frames at " << m_width << "x" << m_height
		<< ": avg " << averageUs << " us, worst " << worstUs << " us  (60fps budget = " << TARGET_FRAME_US << " us) -> "
		<< ((worstUs <= TARGET_FRAME_US) ? "OK" : "OVER BUDGET") << std::endl;
	std::cout << "[benchmark] worst frame #" << worstFrame << ": game rules " << worstStepUs << " us, draw calls (CPU) " << worstSubmitUs
		<< " us, waiting for GPU " << worstGpuWaitUs << " us, game events " << worstEventCount << std::endl;
	std::cout << "[benchmark] frames over budget: " << overBudgetCount << " / " << frameCount << std::endl;
	// 動かない物だけの影の地図を、計測の間（準備運動を含む全フレーム）に何回描き直したか。1 回なら、ずっと使い回せている
	std::cout << "[benchmark] static shadow map rebuilds: " << m_renderer.GetStaticShadowRebuildCount() << " in " << frameCount + WARM_UP_FRAME_COUNT
		<< " frames" << std::endl;
	// 遊んでいる最中にコンパイルしたシェーダーの数。0 でないなら、起動時に済ませ忘れたシェーダーがあり、その瞬間に画面が止まっている
	std::cout << "[benchmark] late shader compiles: " << m_shaders.GetLateCompileCount() << std::endl;
	// 遊んでいる最中に新しく作った文字の画像の数。1 フレームにたくさん作ると、そのフレームだけ引っかかる
	std::cout << "[benchmark] text images created: " << m_hud.GetCreatedTextImageTotal() << " (most in one frame: "
		<< m_hud.GetMaxCreatedTextImagesPerFrame() << ")" << std::endl;
	// 点光源が、シェーダーで使える数（16）を超えたフレームの数。超えたときは、画面への効き目が大きい順に選んでいる
	std::cout << "[benchmark] point lights over 16: " << m_renderer.GetPointLightOverflowFrameCount() << " frames (most in one frame: "
		<< m_renderer.GetMaxPointLightCount() << ")" << std::endl;
	for (const SlowFrame& slow : slowFrames)
	{
		// 待った先のフレーム番号（測り始める前のフレームなら、番号の代わりに warm-up と出す）
		const bool isFinishedMeasured = slow.finished.frame >= WARM_UP_FRAME_COUNT;
		std::cout << "[benchmark] over budget at frame #" << slow.frame << ": draw calls (CPU) " << slow.submitUs << " us, waiting for GPU " << slow.gpuWaitUs
			<< " us | waited frame #";
		if (isFinishedMeasured)
		{
			std::cout << slow.finished.frame - WARM_UP_FRAME_COUNT;
		}
		else
		{
			std::cout << "warm-up";
		}
		std::cout << ": gpu time ";
		if (slow.hasGpuTime && !slow.isDisjoint)
		{
			std::cout << slow.gpuUs << " us";
		}
		else
		{
			std::cout << "n/a";
		}
		std::cout << ", gpu idle before it ";
		if (slow.hasGap)
		{
			std::cout << slow.gapUs << " us";
		}
		else
		{
			std::cout << "n/a";
		}
		std::cout << ", disjoint " << (slow.isDisjoint ? "yes" : "no") << ", draw items " << slow.finished.drawItemCount
			<< ", particles " << slow.finished.particleCount << ", game events " << slow.finished.eventCount << std::endl;
	}
	if (frameCount > 0)
	{
		std::cout << "[benchmark] average frame: game rules " << totalStepUs / frameCount << " us, draw calls (CPU) " << totalSubmitUs / frameCount
			<< " us, waiting for GPU " << totalGpuWaitUs / frameCount << " us" << std::endl;
	}

	// 描く手順の区切りごとの、GPU の時間（1フレームあたりの平均）。どの効果が重いかを見る
	const GpuProfiler& profiler = m_renderer.GetProfiler();
	uint64_t gpuTotalUs = 0;
	std::cout << "[benchmark] gpu time per frame (us):";
	for (uint32_t i = 0; i < profiler.GetSectionCount(); i++)
	{
		std::cout << " " << profiler.GetSectionName(i) << " " << profiler.GetAverageUs(i);
		gpuTotalUs += profiler.GetAverageUs(i);
	}
	// 区切りの合計（HUD まで含む）と、前のフレームの終わりから次のフレームの始まりまで GPU が止まっていた時間（平均）
	std::cout << " | total " << gpuTotalUs << " | gpu idle between frames " << profiler.GetAverageGapUs() << std::endl;
	m_renderer.GetProfiler().SetEnabled(false);
	std::cout << "[benchmark] d3d11 warnings/errors: " << messageCount << std::endl;
	return (messageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
}

int App::RunWindowed(uint32_t smokeFrameCount, float volume)
{
	const bool isSmokeTest = (smokeFrameCount > 0);

	// 確認モードでは、音量を 0 にしたうえで音の仕組みも動かす（鳴らす経路にエラーが無いかを、音を出さずに確かめる）。
	// ふつうに遊ぶときに音量 0 が指定されたら、音の準備そのものをしない
	const float masterVolume = isSmokeTest ? 0.0f : volume;
	if (isSmokeTest || masterVolume > 0.0f)
	{
		m_audio.SetMasterVolume(masterVolume);
		if (m_audio.Initialize())
		{
			m_audio.StartMusic();
		}
	}
	Window window;
	if (!window.Create(L"ShadowFairy 3D", m_width, m_height, !isSmokeTest) || !m_graphics.CreateSwapChain(window.GetHandle(), m_width, m_height))
	{
		return EXIT_INITIALIZE_FAILED;
	}

	// コントローラーが無くても遊べるので、登録に失敗しても先へ進む
	m_gamepad.Register(window.GetHandle());
	window.SetGamepad(&m_gamepad);

	// ふつうに遊ぶときは、起動した時刻を乱数の種にして、敵の出方と強化の選択肢を毎回変える。
	// 確認モードは、何度動かしても同じ展開になるように、決まった種のままにする
	if (!isSmokeTest)
	{
		m_game.SetRandomSeed(static_cast<uint32_t>(FrameTimer::GetNowUs()));
	}

	ShowTitle();

	FrameTimer timer;
	uint32_t frameCount = 0;
	int messageCount = 0;
	while (window.PumpMessages())
	{
		const uint64_t deltaUs = timer.Tick();

		if (isSmokeTest)
		{
			// 画面に出さない確認では、タイトル → 控室 → チュートリアル → 本番 を自動で順番に通す
			if (frameCount == SMOKE_LOBBY_FRAME_COUNT)
			{
				StartLobby();
			}
			if (frameCount == SMOKE_TITLE_FRAME_COUNT)
			{
				StartTutorial();
			}
			const bool isTutorialOver = (m_screen == AppScreen::Tutorial) && (m_tutorial.IsFinished() || frameCount >= smokeFrameCount / 2);
			if (isTutorialOver)
			{
				StartGame();
			}
			StepScreen(m_demoPilot.Update(m_game), FIXED_STEP_US);
		}
		else
		{
			// 他のウィンドウを触っている間は、キーを拾わない（別のアプリへの入力で猫が動かないように）
			const bool isFocused = (GetForegroundWindow() == window.GetHandle());
			MenuInput menu;
			if (isFocused)
			{
				menu = KeyboardInput::ReadMenu();
				m_gamepad.AddTo(menu);
			}
			HandleMenu(menu, window);

			// タイトルで Esc が押されてウィンドウを閉じた。もう映す先が無いので、このフレームは描かずに終わる
			if (window.GetHandle() == nullptr)
			{
				continue;
			}
			StepScreen(isFocused ? ReadPlayerInput() : GameInput(), deltaUs);
		}
		RenderGameFrame();

		// できあがった絵を、ウィンドウに映す画像へ写して表示する
		m_graphics.GetContext()->CopyResource(m_graphics.GetBackBuffer(), m_renderer.GetOutput().GetTexture());
		m_graphics.Present();
		messageCount += m_graphics.ReportDebugMessages();

		frameCount++;
		if (isSmokeTest && frameCount >= smokeFrameCount)
		{
			break;
		}
	}

	m_audio.Shutdown();

	if (isSmokeTest)
	{
		std::cout << "[smoke] " << frameCount << " frames through the swap chain, d3d11 warnings/errors: " << messageCount
			<< ", late shader compiles: " << m_shaders.GetLateCompileCount() << std::endl;
		return (messageCount > 0) ? EXIT_GRAPHICS_ERRORS : EXIT_OK;
	}
	return EXIT_OK;
}

float App::GetAspectRatio() const
{
	return static_cast<float>(m_width) / static_cast<float>(m_height);
}

std::wstring App::FindProjectRoot()
{
	wchar_t exePath[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	std::wstring directory = exePath;

	for (int depth = 0; depth < MAX_PARENT_SEARCH_DEPTH; depth++)
	{
		const size_t separator = directory.find_last_of(L"\\/");
		if (separator == std::wstring::npos)
		{
			break;
		}
		directory = directory.substr(0, separator);

		const std::wstring marker = directory + L"/shaders/Common.hlsli";
		if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES)
		{
			return directory;
		}
	}
	return L"";
}

void App::GrantShowcasePowers()
{
	m_game.GrantUpgrade(UpgradeKind::PincerLightning);
	m_game.GrantUpgrade(UpgradeKind::PincerLightning);
	m_game.GrantUpgrade(UpgradeKind::Shockwave);
	m_game.GrantUpgrade(UpgradeKind::SecondRing);
	m_game.GrantUpgrade(UpgradeKind::Tension);
}

bool App::IsGameScene(const std::string& sceneName)
{
	return sceneName.empty() || sceneName.rfind("game_attack_", 0) == 0 || sceneName == "game" || sceneName == "game_upgrade" || sceneName == "game_over" || sceneName == "game_clear" || sceneName == "game_close"
		|| sceneName == "game_powers" || sceneName == "game_boss" || sceneName == "game_boss_over" || sceneName == "game_boss_over_skills" || sceneName == "game_boss_retry"
		|| sceneName == "game_fusion" || sceneName == "game_fusion_close" || sceneName == "game_fusion_front"
		|| sceneName == "lobby" || sceneName == "lobby_wide" || sceneName == "lobby_portal" || sceneName == "game_wide"
		|| sceneName == "title" || sceneName == "tutorial" || sceneName == "game_bullets" || sceneName == "game_orbs" || sceneName == "game_pinch" || sceneName == "game_turret" || sceneName == "game_double_hurt" || sceneName == "game_double_hurt_hp";
}
