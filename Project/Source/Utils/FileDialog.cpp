#include "FileDialog.h"

#include "Application.h"

#include "imgui.h"
#include "IconsForkAwesome.h"
#include "Math/MathFunc.h"
#include <algorithm>
#include <vector>
#include <string.h>
#include <fstream>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <limits.h>
#include <libgen.h>
#endif

// Platform-specific path separator
#ifdef _WIN32
#define PATH_SEP "\\"
#else
#define PATH_SEP "/"
#endif

struct FileDialogContext {
	std::string workingDirectory_ = "";

	char currentSelectedPath_[FILENAME_MAX] = {'\0'};
	char fileName_[FILENAME_MAX] = {'\0'};
	std::string title_ = "";
	std::string currentDrive_ = "";
	bool open_ = false;
	AllowedExtensionsFlag ext_ = AllowedExtensionsFlag::ALL;
	std::string selectedPath_ = "";
	bool saveMode_ = false;
	bool override_ = false;
};

static FileDialogContext* fileDialogContext = nullptr;

void FileDialog::CreateContext() {
	RELEASE(fileDialogContext);
	fileDialogContext = new FileDialogContext();

#ifdef _WIN32
	TCHAR NPath[MAX_PATH];
	GetCurrentDirectory(MAX_PATH, NPath);
	fileDialogContext->workingDirectory_ = NPath;
#else
	char NPath[PATH_MAX];
	if (getcwd(NPath, sizeof(NPath)) != nullptr) {
		fileDialogContext->workingDirectory_ = NPath;
	}
#endif
}

void FileDialog::DestroyContext() {
	RELEASE(fileDialogContext);
}

void FileDialog::Init(const std::string& title, bool saveMode, AllowedExtensionsFlag ext, const char* specificPath) {
	fileDialogContext->title_ = title;
	if (fileDialogContext->workingDirectory_ == "") {
		sprintf(fileDialogContext->currentSelectedPath_, GetAbsolutePath(".").c_str());
	} else {
#ifdef _WIN32
		sprintf(fileDialogContext->currentSelectedPath_, (fileDialogContext->workingDirectory_ + ((specificPath!=nullptr) ? (std::string("\\") + specificPath) : "")).c_str());
#else
		sprintf(fileDialogContext->currentSelectedPath_, (fileDialogContext->workingDirectory_ + ((specificPath!=nullptr) ? (std::string("/") + specificPath) : "")).c_str());
#endif
			
	}
	fileDialogContext->saveMode_ = saveMode;
#ifdef _WIN32
	fileDialogContext->currentDrive_ = std::string() + fileDialogContext->currentSelectedPath_[0] + ":";
#else
	fileDialogContext->currentDrive_ = "/"; // On Unix-like systems, root is "/"
#endif
	fileDialogContext->ext_ = ext;
	fileDialogContext->override_ = false;
	memset(fileDialogContext->fileName_, 0, FILENAME_MAX);
	ImGui::OpenPopup(title.c_str());
}

bool FileDialog::OverrideAlertDialog(const std::string& file) {
	ImGui::SetNextWindowSize(ImVec2(400, 120), ImGuiCond_FirstUseEver);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 10));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;

	if (ImGui::BeginPopupModal("Override alert", nullptr, flags)) {
		std::string message = "Do you want to overwrite " + file + "?";
		ImGui::TextWrapped(message.c_str());
		ImGui::NewLine();
		ImGui::NewLine();
		ImGui::SameLine(ImGui::GetWindowWidth() - 120);
		if (ImGui::Button("Yes", ImVec2(50, 20))) {
			fileDialogContext->override_ = true;
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			ImGui::PopStyleVar();
			return true;
		}

		ImGui::SameLine(ImGui::GetWindowWidth() - 60);
		if (ImGui::Button("Cancel")) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			ImGui::PopStyleVar();
			return false;
		}

		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	return false;
}

bool FileDialog::OpenDialog(const std::string& title, std::string& selectedPath) {
	ImGui::SetNextWindowSize(ImVec2(800, 640), ImGuiCond_FirstUseEver);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
		//DriversCombo
		ImGui::PushItemWidth(4 * ImGui::GetFontSize());
		if (ImGui::BeginCombo("##Drives", fileDialogContext->currentDrive_.c_str())) {
			std::vector<std::string> drives = GetDrives();
			for (std::string& drive : drives) {
				if (ImGui::Selectable(drive.c_str(), fileDialogContext->currentDrive_[0] == drive[0])) {
					fileDialogContext->currentDrive_ = drive;
					sprintf(fileDialogContext->currentSelectedPath_, drive.c_str());
				}
			}
			ImGui::EndCombo();
		}
		ImGui::PopItemWidth();

		//RouteInput
		ImGui::SameLine();
		ImGui::PushItemWidth(-1);
		ImGui::InputText("##route", fileDialogContext->currentSelectedPath_, FILENAME_MAX);
		ImGui::PopItemWidth();

		//FileExplorer
		float reserveHeight = ImGui::GetFrameHeightWithSpacing();
		ImGui::BeginChild("FileExplorer", ImVec2(0, -reserveHeight), true);
		for (std::string& file : GetFilesInFolder(fileDialogContext->currentSelectedPath_, fileDialogContext->ext_)) {
			std::string icon = ICON_FK_FILE;
			std::string absoluteFilePath = std::string(fileDialogContext->currentSelectedPath_) + PATH_SEP + file;
			bool isDirectory = IsDirectory(absoluteFilePath.c_str());
			if (isDirectory) icon = ICON_FK_FOLDER;

			std::string selectableLabel = std::string(icon + " ") + file;
			if (ImGui::Selectable(selectableLabel.c_str())) {
				if (isDirectory) {
					if ((fileDialogContext->selectedPath_ == absoluteFilePath)) {
						if (file == "..") {
							sprintf(fileDialogContext->currentSelectedPath_, GetFileFolder(fileDialogContext->currentSelectedPath_).c_str());
						} else {
							sprintf(fileDialogContext->currentSelectedPath_, absoluteFilePath.c_str());
						}
						fileDialogContext->selectedPath_ = "";
					} else {
						fileDialogContext->selectedPath_ = absoluteFilePath.c_str();
					}
				} else {
					fileDialogContext->selectedPath_ = absoluteFilePath.c_str();
					if (fileDialogContext->saveMode_) sprintf(fileDialogContext->fileName_, GetFileNameAndExtension(absoluteFilePath.c_str()).c_str());
				}
			}
		}
		selectedPath = fileDialogContext->selectedPath_;
		ImGui::EndChild();

		//SelectedPath
		if (fileDialogContext->saveMode_) {
			ImGui::PushItemWidth(6 * ImGui::GetFontSize());
			ImGui::LabelText("##FileName", "File name:");
			ImGui::PopItemWidth();
			ImGui::SameLine();
			ImGui::PushItemWidth(25 * ImGui::GetFontSize());
			ImGui::InputText("##FileName", fileDialogContext->fileName_, FILENAME_MAX);
			ImGui::PopItemWidth();
		} else {
			ImGui::Text(fileDialogContext->selectedPath_.c_str());
		}

		//Buttons
		ImGui::SameLine(ImGui::GetWindowWidth() - 120);
		if (ImGui::Button((fileDialogContext->saveMode_) ? "Save" : "Accept", ImVec2(50, 20))) {
			selectedPath = (fileDialogContext->saveMode_) ? std::string(fileDialogContext->currentSelectedPath_) + PATH_SEP + std::string(fileDialogContext->fileName_) : fileDialogContext->selectedPath_;

			if (!fileDialogContext->saveMode_ || !Exists(selectedPath.c_str())) {
				ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
				return true;
			} else if (fileDialogContext->saveMode_) {
				ImGui::OpenPopup("Override alert");
			}
		}
		if (fileDialogContext->override_) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return true;
		}

		OverrideAlertDialog(GetFileNameAndExtension(selectedPath.c_str()));
		ImGui::SameLine(ImGui::GetWindowWidth() - 60);
		if (ImGui::Button("Cancel")) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	return false;
}

bool FileDialog::IsDirectory(const char* path) {
#ifdef _WIN32
	DWORD ftyp = GetFileAttributesA(path);
	return ftyp & FILE_ATTRIBUTE_DIRECTORY;
#else
	struct stat statbuf;
	if (stat(path, &statbuf) != 0) return false;
	return S_ISDIR(statbuf.st_mode);
#endif
}

std::vector<std::string> FileDialog::GetDrives() {
	std::vector<std::string> drives;
#ifdef _WIN32
	DWORD mask = GetLogicalDrives();
	for (int i = 0; i < 26; ++i) {
		if (!(mask & (1 << i))) continue;

		char letter = 'A' + i;
		std::string drive = std::string() + letter + ":";
		drives.push_back(drive);
	}
#else
	// On Unix-like systems, we just have root
	drives.push_back("/");
	// Optionally add common mount points
	if (std::filesystem::exists("/Volumes")) {
		drives.push_back("/Volumes");
	}
	if (std::filesystem::exists(std::string(getenv("HOME") ? getenv("HOME") : ""))) {
		drives.push_back(getenv("HOME"));
	}
#endif

	return drives;
}

std::vector<std::string> FileDialog::GetFileExtensions(AllowedExtensionsFlag ext) {
	std::vector<std::string> filters;
	for (int i = (int) ext, pos = 0; i > 0; i >>= 1, ++pos) {
		if (i & 1) {
			filters.push_back(extensions[pos]);
		}
	}
	return filters;
}

std::vector<std::string> FileDialog::GetFilesInFolder(const char* folderPath, AllowedExtensionsFlag extFilter) {
	std::vector<std::string> filePaths;
	bool filter = (extFilter != AllowedExtensionsFlag::ALL);
	std::vector<std::string> allowedExt = GetFileExtensions(extFilter);

#ifdef _WIN32
	std::string folderPathEx = std::string(folderPath) + "\\*";
	WIN32_FIND_DATA data;
	HANDLE handle = FindFirstFile(folderPathEx.c_str(), &data);
	if (handle == INVALID_HANDLE_VALUE) return filePaths;

	while (FindNextFile(handle, &data)) {
		if (IsDirectory((std::string(folderPath) + "\\" + data.cFileName).c_str()) || (!filter) || (std::find(allowedExt.begin(), allowedExt.end(), GetFileExtension(data.cFileName)) != allowedExt.end())) {
			filePaths.push_back(data.cFileName);
		}
	};

	FindClose(handle);
#else
	DIR* dir = opendir(folderPath);
	if (dir == nullptr) return filePaths;

	struct dirent* entry;
	while ((entry = readdir(dir)) != nullptr) {
		std::string fullPath = std::string(folderPath) + "/" + entry->d_name;
		if (IsDirectory(fullPath.c_str()) || (!filter) || (std::find(allowedExt.begin(), allowedExt.end(), GetFileExtension(entry->d_name)) != allowedExt.end())) {
			filePaths.push_back(entry->d_name);
		}
	}

	closedir(dir);
#endif

	return filePaths;
}

std::string FileDialog::GetFileNameAndExtension(const char* filePath) {
	const char* lastSlash = strrchr(filePath, '/');
	const char* lastBackslash = strrchr(filePath, '\\');
	const char* lastSeparator = Max(lastSlash, lastBackslash);

	if (lastSeparator == nullptr) {
		return filePath;
	}

	const char* fileNameAndExtension = lastSeparator + 1;
	return fileNameAndExtension;
}

std::string FileDialog::GetFileName(const char* filePath) {
	const char* lastSlash = strrchr(filePath, '/');
	const char* lastBackslash = strrchr(filePath, '\\');
	const char* lastSeparator = Max(lastSlash, lastBackslash);

	const char* fileName = lastSeparator == nullptr ? filePath : lastSeparator + 1;
	const char* lastDot = strrchr(fileName, '.');

	if (lastDot == nullptr || lastDot == fileName) {
		return fileName;
	}

	return std::string(fileName).substr(0, lastDot - fileName);
}

std::string FileDialog::GetFileExtension(const char* filePath) {
	const char* lastSlash = strrchr(filePath, '/');
	const char* lastBackslash = strrchr(filePath, '\\');
	const char* lastSeparator = Max(lastSlash, lastBackslash);
	const char* lastDot = strrchr(filePath, '.');

	if (lastDot == nullptr || lastDot == filePath || lastDot < lastSeparator || lastDot == lastSeparator + 1) {
		return std::string();
	}

	std::string extension = std::string(lastDot);
	std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);
	return extension;
}

std::string FileDialog::GetFileFolder(const char* filePath) {
	const char* lastSlash = strrchr(filePath, '/');
	const char* lastBackslash = strrchr(filePath, '\\');
	const char* lastSeparator = Max(lastSlash, lastBackslash);

	if (lastSeparator == nullptr) {
		return std::string();
	}

	return std::string(filePath).substr(0, lastSeparator - filePath);
}

std::string FileDialog::GetAbsolutePath(const char* filePath) {
#ifdef _WIN32
	char buff[FILENAME_MAX];
	GetModuleFileName(NULL, buff, FILENAME_MAX);
	return std::string(buff) + filePath;
#else
	char buff[PATH_MAX];
	if (realpath(filePath, buff) != nullptr) {
		return std::string(buff);
	}
	return std::string(filePath);
#endif
}

std::string FileDialog::GetRelativePath(const char* filePath) {
	std::filesystem::path absolutePath(filePath);
	std::filesystem::path basePath(fileDialogContext->workingDirectory_.c_str());
	std::string relativePath = std::filesystem::relative(absolutePath, basePath).string();
	std::replace(relativePath.begin(), relativePath.end(), '\\', '/');
	return relativePath;
}

inline bool FileDialog::Exists(const char* filePath) {
	std::ifstream f(filePath);
	return f.good();
}

void FileDialog::Copy(const char* path, const char* newPath) {
#ifdef _WIN32
	CopyFile(path, newPath, false);
#else
	std::filesystem::copy(path, newPath, std::filesystem::copy_options::overwrite_existing);
#endif
}
