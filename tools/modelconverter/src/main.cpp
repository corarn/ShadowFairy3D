// モデルのコンバーター（オフラインの道具。ゲームの外で、モデルを変えたときに動かす）
//
//   ModelConverter <入力.fbx> [-o <出力.gmdl>] [--scale <倍率>] [--dump]   … FBX を読んで .gmdl を書く
//   ModelConverter --info <ファイル.gmdl>                                    … .gmdl の中身を表示して、検査する
//   ModelConverter --test                                                    … 書いて読んで同じになるかの試験
//
// 出力先を省くと、入力と同じ名前で拡張子を .gmdl にしたファイルを、入力と同じフォルダに書く。
// まとめて変換するときは tools/convert_models.ps1 を使う。
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#include "AssimpImporter.h"
#include "RoundTripTest.h"
#include "model/ModelBinary.h"

namespace
{
	// 使い方を出す（コンソールの文字コードに左右されないよう、英語で出す）
	void PrintUsage()
	{
		std::cout << "usage:" << std::endl;
		std::cout << "  ModelConverter <input.fbx> [-o <output.gmdl>] [--scale <factor>] [--dump]" << std::endl;
		std::cout << "  ModelConverter --info <file.gmdl>" << std::endl;
		std::cout << "  ModelConverter --test" << std::endl;
	}

	// エラーの文に入れるため、パスを UTF-8 にする
	std::string ToUtf8(const std::filesystem::path& path)
	{
		const auto utf8 = path.u8string();
		return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
	}

	// 問題の一覧を出す
	void PrintProblems(const std::vector<std::string>& problems)
	{
		for (const std::string& problem : problems)
		{
			std::cout << "  - " << problem << std::endl;
		}
	}

	// --info: .gmdl を読んで、中身の要約を出し、検査する
	int RunInfo(const std::filesystem::path& path)
	{
		ModelData model;
		std::string error;
		if (!ModelBinary::ReadFromFile(path, model, error))
		{
			std::cout << "error: " << error << std::endl;
			return EXIT_FAILURE;
		}
		std::cout << "file      : " << ToUtf8(path.filename()) << " (" << std::filesystem::file_size(path) << " bytes)" << std::endl;
		std::cout << ModelFormat::Describe(model);

		std::vector<std::string> problems;
		if (!ModelFormat::Validate(model, problems))
		{
			std::cout << "error: validation failed" << std::endl;
			PrintProblems(problems);
			return EXIT_FAILURE;
		}
		std::cout << "validate  : ok" << std::endl;
		return EXIT_SUCCESS;
	}

	// 変換: FBX → ModelData → 検査 → .gmdl
	int RunConvert(const std::filesystem::path& input, std::filesystem::path output, float scale, bool isDump)
	{
		if (output.empty())
		{
			output = input;
			output.replace_extension(ModelBinary::FILE_EXTENSION);
		}

		ModelData model;
		std::string error;
		if (!AssimpImporter::Import(input, scale, model, error))
		{
			std::cout << "error: " << ToUtf8(input.filename()) << ": " << error << std::endl;
			return EXIT_FAILURE;
		}

		// 出口の検査。壊れたものは書かない
		std::vector<std::string> problems;
		if (!ModelFormat::Validate(model, problems))
		{
			std::cout << "error: " << ToUtf8(input.filename()) << ": converted model is broken" << std::endl;
			PrintProblems(problems);
			return EXIT_FAILURE;
		}
		if (!ModelBinary::WriteToFile(model, output, error))
		{
			std::cout << "error: " << error << std::endl;
			return EXIT_FAILURE;
		}

		std::cout << ToUtf8(input.filename()) << " -> " << ToUtf8(output.filename()) << " (" << model.vertices.size()
			<< " vertices, " << model.indices.size() / ModelFormat::INDICES_PER_TRIANGLE << " triangles, "
			<< model.subsets.size() << " subsets)" << std::endl;
		if (isDump)
		{
			std::cout << ModelFormat::Describe(model);
		}
		return EXIT_SUCCESS;
	}
}

// 日本語のパスを正しく受け取るため、wmain（UTF-16 の引数）で受ける
int wmain(int argc, wchar_t** argv)
{
	if (argc < 2)
	{
		PrintUsage();
		return EXIT_FAILURE;
	}

	std::filesystem::path input;
	std::filesystem::path output;
	float scale = 1.0f;
	bool isDump = false;
	bool isInfo = false;
	for (int i = 1; i < argc; ++i)
	{
		const std::wstring argument = argv[i];
		const bool hasValue = (i + 1 < argc);
		if (argument == L"-h" || argument == L"--help")
		{
			PrintUsage();
			return EXIT_SUCCESS;
		}
		else if (argument == L"--test")
		{
			return RoundTripTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
		}
		else if (argument == L"--info")
		{
			isInfo = true;
		}
		else if (argument == L"--dump")
		{
			isDump = true;
		}
		else if ((argument == L"-o" || argument == L"--output") && hasValue)
		{
			output = argv[++i];
		}
		else if (argument == L"--scale" && hasValue)
		{
			scale = std::stof(argv[++i]);
		}
		else if (!argument.empty() && argument[0] == L'-')
		{
			std::cout << "error: unknown option or missing value: " << ToUtf8(argument) << std::endl;
			PrintUsage();
			return EXIT_FAILURE;
		}
		else
		{
			input = argument;
		}
	}

	if (input.empty())
	{
		std::cout << "error: no input file" << std::endl;
		PrintUsage();
		return EXIT_FAILURE;
	}
	if (isInfo)
	{
		return RunInfo(input);
	}
	return RunConvert(input, output, scale, isDump);
}
