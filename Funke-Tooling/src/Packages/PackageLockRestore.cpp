#include "pch.hpp"
#include "Packages/PackageLockRestore.hpp"

#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <system_error>

namespace Funke {

	namespace {

		bool IsHex(std::string_view text) {
			return !text.empty() && std::all_of(text.begin(), text.end(),
				[](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
		}

		std::string ToLower(std::string text) {
			for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return text;
		}

		std::string Trim(std::string_view text) {
			size_t begin = 0;
			size_t end = text.size();
			while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
			while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
			return std::string(text.substr(begin, end - begin));
		}

		// Process output mixes stderr warnings in; the answer is the last non-empty line.
		std::string LastLine(std::string_view output) {
			std::string last;
			size_t start = 0;
			while (start <= output.size()) {
				const size_t end = output.find('\n', start);
				const std::string line = Trim(output.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
				if (!line.empty()) last = line;
				if (end == std::string_view::npos) break;
				start = end + 1;
			}
			return last;
		}

		std::vector<std::string> GitCommand(const std::filesystem::path& directory) {
			// ext:: would run a command; an interactive credential prompt would stall the worker.
			std::vector<std::string> command{ "git", "-c", "protocol.ext.allow=never", "-c", "credential.interactive=false" };
			if (!directory.empty()) {
				command.push_back("-C");
				command.push_back(Path::ToUtf8(directory));
			}
			return command;
		}

		Process::Result RunGit(const std::filesystem::path& directory, std::initializer_list<std::string> args,
			std::chrono::milliseconds timeout = std::chrono::minutes(1)) {
			std::vector<std::string> command = GitCommand(directory);
			command.insert(command.end(), args.begin(), args.end());
			return Process::Run(command, {}, timeout);
		}

		std::string DescribeFailure(const Process::Result& result) {
			if (result.TimedOut) return "timed out";
			const std::string output = Trim(result.Output);
			return output.empty() ? "exit code " + std::to_string(result.ExitCode) : output;
		}

		bool IsSkippedDirectory(const std::filesystem::path& name) {
			const std::string text = ToLower(Path::ToUtf8(name));
			return text == ".git" || text == ".vs" || text == "obj" || text == "bin-int";
		}

		bool SameVersion(const std::string& locked, const PackageManifest& manifest) {
			if (manifest.VersionText == locked) return true;
			const auto expected = SemanticVersion::Parse(locked);
			return expected && manifest.Version && *expected == *manifest.Version;
		}

		bool VerifyManifest(const std::filesystem::path& directory, const PackageLockEntry& entry, std::string& outError) {
			PackageManifest manifest;
			std::string error;
			if (!PackageManifest::TryLoad(Path::ToUtf8(directory), manifest, &error)) {
				outError = "it does not contain a valid funke-package.lua (" + error + ")";
				return false;
			}
			if (manifest.Name != entry.Name) {
				outError = "it contains the package '" + manifest.Name + "' instead of '" + entry.Name + "'";
				return false;
			}
			if (!entry.Version.empty() && !SameVersion(entry.Version, manifest)) {
				outError = "it contains version " + manifest.VersionText + " instead of the locked " + entry.Version;
				return false;
			}
			return true;
		}

		bool FetchGitCommit(const PackageLockEntry& entry, const std::filesystem::path& stage,
			std::chrono::milliseconds timeout, std::string& outError) {
			std::error_code ec;
			std::filesystem::create_directories(stage, ec);
			if (const Process::Result init = RunGit(stage, { "init", "-q" }); !init.Succeeded()) {
				outError = "git init failed: " + DescribeFailure(init);
				return false;
			}

			// Fetching the commit itself means a newer branch head can never be picked up instead.
			Process::Result fetch = RunGit(stage, { "fetch", "--quiet", "--depth", "1", "--no-tags", "--", entry.Url, entry.Commit }, timeout);
			if (!fetch.Succeeded()) {
				const Process::Result reach = RunGit({}, { "ls-remote", "--heads", "--", entry.Url }, timeout);
				if (!reach.Succeeded()) {
					outError = "could not reach " + entry.Url + " (offline, no access, or the repository moved): " + DescribeFailure(reach);
					return false;
				}
				// Servers that refuse a fetch by commit id still serve it as part of their refs.
				fetch = RunGit(stage, { "fetch", "--quiet", "--no-tags", "--", entry.Url,
					"+refs/heads/*:refs/remotes/origin/*", "+refs/tags/*:refs/tags/*" }, timeout);
				if (!fetch.Succeeded()) {
					outError = "git fetch from " + entry.Url + " failed: " + DescribeFailure(fetch);
					return false;
				}
				if (!RunGit(stage, { "cat-file", "-e", entry.Commit + "^{commit}" }).Succeeded()) {
					outError = "the locked commit " + entry.Commit + " no longer exists in " + entry.Url
						+ " (history was rewritten or the branch deleted)";
					return false;
				}
			}

			if (const Process::Result checkout = RunGit(stage, { "-c", "advice.detachedHead=false", "checkout", "-q", "--detach", entry.Commit });
				!checkout.Succeeded()) {
				outError = "git checkout of " + entry.Commit + " failed: " + DescribeFailure(checkout);
				return false;
			}
			std::string head;
			std::string ref;
			std::string readError;
			if (!PackageLockSources::ReadGitCheckout(stage, head, ref, &readError) || ToLower(head) != ToLower(entry.Commit)) {
				outError = "the checkout is at " + (head.empty() ? readError : head) + " instead of the locked commit " + entry.Commit;
				return false;
			}
			RunGit(stage, { "remote", "add", "origin", entry.Url });
			return true;
		}

		bool CopyTree(const std::filesystem::path& from, const std::filesystem::path& to, std::string& outError) {
			std::error_code ec;
			std::filesystem::create_directories(to.parent_path(), ec);
			std::filesystem::copy(from, to, std::filesystem::copy_options::recursive, ec);
			if (ec) {
				outError = ec.message();
				return false;
			}
			return true;
		}

		bool MoveTree(const std::filesystem::path& from, const std::filesystem::path& to, std::string& outError) {
			std::error_code ec;
			std::filesystem::rename(from, to, ec);
			if (!ec) return true;
			// Packages/ may sit on another volume (junction); fall back to copy + delete.
			if (!CopyTree(from, to, outError)) {
				std::filesystem::remove_all(to, ec);
				return false;
			}
			std::filesystem::remove_all(from, ec);
			return true;
		}

	} // namespace

	namespace PackageLockSources {

		std::string StripCredentials(std::string_view url) {
			std::string text = Trim(url);
			const size_t scheme = text.find("://");
			if (scheme == std::string::npos) return text;
			const size_t authorityStart = scheme + 3;
			const size_t authorityEnd = text.find_first_of("/?#", authorityStart);
			const size_t at = text.rfind('@', authorityEnd == std::string::npos ? std::string::npos : authorityEnd);
			if (at == std::string::npos || at < authorityStart) return text;
			// ssh://git@host keeps its account name; anything with a password or token on http(s) goes.
			const std::string userInfo = text.substr(authorityStart, at - authorityStart);
			const bool isSsh = ToLower(text.substr(0, scheme)) == "ssh";
			if (isSsh && userInfo.find(':') == std::string::npos) return text;
			return text.substr(0, authorityStart) + text.substr(at + 1);
		}

		bool IsCommitId(std::string_view text) {
			return (text.size() == 40 || text.size() == 64) && IsHex(text);
		}

		bool IsAllowedGitUrl(std::string_view url) {
			if (url.empty() || url.front() == '-' || url.find("::") != std::string_view::npos) return false;
			const std::string lower = ToLower(std::string(url));
			return lower.starts_with("https://") || lower.starts_with("ssh://") || lower.starts_with("git@")
				|| lower.starts_with("file://");
		}

		bool ReadGitCheckout(const std::filesystem::path& directory, std::string& outCommit, std::string& outRef,
			std::string* outError) {
			outCommit.clear();
			outRef.clear();
			const Process::Result head = RunGit(directory, { "rev-parse", "HEAD" });
			const std::string commit = ToLower(LastLine(head.Output));
			if (!head.Succeeded() || !IsCommitId(commit)) {
				if (outError) *outError = "not a git checkout: " + DescribeFailure(head);
				return false;
			}
			outCommit = commit;
			if (const Process::Result branch = RunGit(directory, { "symbolic-ref", "-q", "--short", "HEAD" }); branch.Succeeded()) {
				outRef = LastLine(branch.Output);
			}
			return true;
		}

		bool ComputeContentSha256(const std::filesystem::path& directory, std::string& outHex, std::string* outError) {
			outHex.clear();
			std::error_code ec;
			if (!std::filesystem::is_directory(directory, ec)) {
				if (outError) *outError = Path::ToUtf8(directory) + " is not a folder";
				return false;
			}
			std::vector<std::pair<std::string, std::filesystem::path>> files;
			std::filesystem::recursive_directory_iterator it(directory, ec);
			if (ec) {
				if (outError) *outError = ec.message();
				return false;
			}
			const std::filesystem::recursive_directory_iterator end;
			for (; it != end; it.increment(ec)) {
				if (ec) {
					if (outError) *outError = ec.message();
					return false;
				}
				std::error_code typeError;
				if (it->is_directory(typeError)) {
					if (IsSkippedDirectory(it->path().filename())) it.disable_recursion_pending();
					continue;
				}
				if (!it->is_regular_file(typeError)) continue;
				files.emplace_back(Path::ToUtf8(it->path().lexically_relative(directory).generic_u8string()), it->path());
			}
			if (ec) {
				if (outError) *outError = ec.message();
				return false;
			}
			std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

			std::string listing;
			for (const auto& [relative, path] : files) {
				std::string fileHash;
				std::string error;
				if (!Hash::Sha256OfFile(path, fileHash, error)) {
					if (outError) *outError = error;
					return false;
				}
				listing += relative;
				listing += '\0';
				listing += fileHash;
				listing += '\n';
			}
			outHex = Hash::Sha256OfBytes(listing.data(), listing.size());
			return true;
		}

		std::string MakeLocalPath(const std::filesystem::path& source, const std::filesystem::path& projectRoot) {
			std::error_code ec;
			std::filesystem::path absolute = std::filesystem::weakly_canonical(source, ec);
			if (ec) absolute = source.lexically_normal();
			if (!projectRoot.empty()) {
				std::filesystem::path root = std::filesystem::weakly_canonical(projectRoot, ec);
				if (ec) root = projectRoot.lexically_normal();
				const std::filesystem::path relative = absolute.lexically_relative(root);
				const bool inside = !relative.empty() && relative.is_relative() && *relative.begin() != "..";
				if (inside) return Path::ToUtf8(relative.generic_u8string());
			}
			return Path::ToUtf8(absolute.generic_u8string());
		}

		std::filesystem::path ResolveLocalPath(std::string_view recorded, const std::filesystem::path& projectRoot) {
			const std::filesystem::path path = Path::FromUtf8(std::string(recorded));
			if (path.empty() || path.is_absolute() || projectRoot.empty()) return path.lexically_normal();
			return (projectRoot / path).lexically_normal();
		}

		bool MakeGitEntry(const std::string& name, const std::string& version, std::string_view url,
			const std::filesystem::path& checkout, PackageLockEntry& outEntry, std::string* outError) {
			outEntry = {};
			outEntry.Name = name;
			outEntry.Version = version;
			outEntry.Source = "git";
			outEntry.Url = StripCredentials(url);
			return ReadGitCheckout(checkout, outEntry.Commit, outEntry.Ref, outError);
		}

		bool MakeLocalEntry(const std::string& name, const std::string& version, const std::filesystem::path& source,
			const std::filesystem::path& projectRoot, PackageLockEntry& outEntry, std::string* outError) {
			outEntry = {};
			outEntry.Name = name;
			outEntry.Version = version;
			outEntry.Source = "local";
			outEntry.Path = MakeLocalPath(source, projectRoot);
			return ComputeContentSha256(source, outEntry.ContentSha256, outError);
		}

		void RefreshFromDisk(PackageLock& lock, const std::vector<PackageManifest>& manifests) {
			for (PackageLockEntry& entry : lock.Packages) {
				if (entry.Source != "git") continue;
				const auto manifest = std::find_if(manifests.begin(), manifests.end(),
					[&](const PackageManifest& candidate) { return candidate.Name == entry.Name; });
				if (manifest == manifests.end() || manifest->PackageDir.empty()) continue;
				const std::filesystem::path directory = Path::FromUtf8(manifest->PackageDir);
				std::error_code ec;
				if (!std::filesystem::exists(directory / ".git", ec)) continue;
				std::string commit;
				std::string ref;
				if (!ReadGitCheckout(directory, commit, ref)) continue;
				entry.Commit = commit;
				if (!ref.empty()) entry.Ref = ref;
			}
		}

		Availability Describe(const PackageLockEntry& entry, const std::filesystem::path& projectRoot) {
			const std::string label = entry.Name + " " + entry.Version;
			const std::string target = "Packages/" + entry.Name;
			if (entry.Source == "git") {
				if (!IsAllowedGitUrl(entry.Url)) {
					return { false, label + ": the lock has no usable git URL; install it again with Install from git URL." };
				}
				if (!IsCommitId(entry.Commit)) {
					return { false, label + ": the lock names no commit (written by an older Funke). Install " + entry.Url
						+ " again with Install from git URL; that takes the current branch head and pins its commit." };
				}
				return { true, label + ": git " + entry.Url + " @ " + entry.Commit.substr(0, 12) };
			}
			if (entry.Source == "local") {
				if (entry.Path.empty() || !Hash::IsSha256Hex(entry.ContentSha256)) {
					return { false, label + ": the lock records no source folder. Copy the package into " + target
						+ " by hand or install it again with Install from disk." };
				}
				const std::filesystem::path source = ResolveLocalPath(entry.Path, projectRoot);
				std::error_code ec;
				if (!std::filesystem::is_directory(source, ec)) {
					return { false, label + ": the local folder " + entry.Path + " is not on this machine. Make it available there, "
						"or copy exactly this version into " + target + "." };
				}
				return { true, label + ": copy from " + entry.Path + " (contents must match the lock)" };
			}
			return { false, label + ": copy it into " + target + " by hand (source: " + entry.Source + ")." };
		}

	} // namespace PackageLockSources

	LockedSourceRestoreResult RestoreLockedSources(const std::vector<PackageLockEntry>& entries,
		const std::filesystem::path& projectRoot, const std::filesystem::path& packagesDir,
		const LockedSourceRestoreOptions& options) {
		LockedSourceRestoreResult result;
		if (entries.empty()) {
			result.Success = true;
			return result;
		}

		static std::atomic<uint64_t> s_Counter{ 0 };
		const std::filesystem::path stagingRoot = projectRoot / ".funke" / "restore-staging"
			/ (std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++s_Counter));
		struct StagingCleanup {
			std::filesystem::path Root;
			~StagingCleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); }
		} cleanup{ stagingRoot };

		auto fail = [&](const PackageLockEntry& entry, const std::string& reason) {
			result.Error = entry.Name + " " + entry.Version + ": " + reason;
			result.InstalledFolders.clear();
			result.LockHints.clear();
			return result;
		};

		std::vector<std::filesystem::path> staged;
		for (size_t i = 0; i < entries.size(); ++i) {
			const PackageLockEntry& entry = entries[i];
			if (options.Progress) options.Progress(i, entry);

			const PackageLockSources::Availability availability = PackageLockSources::Describe(entry, projectRoot);
			if (!availability.Restorable) {
				result.Error = availability.Text;
				return result;
			}
			if (!PackageManifest::IsValidName(entry.Name)) return fail(entry, "the locked name is not a valid package name.");
			std::error_code ec;
			if (std::filesystem::exists(packagesDir / Path::FromUtf8(entry.Name), ec)) {
				return fail(entry, "Packages/" + entry.Name + " already exists but does not hold this package; move it away and restore again.");
			}

			const std::filesystem::path stage = stagingRoot / Path::FromUtf8(entry.Name);
			std::string error;
			if (entry.Source == "git") {
				if (!FetchGitCommit(entry, stage, options.GitTimeout, error)) return fail(entry, error);
			}
			else {
				const std::filesystem::path source = PackageLockSources::ResolveLocalPath(entry.Path, projectRoot);
				std::string sourceHash;
				if (!PackageLockSources::ComputeContentSha256(source, sourceHash, &error)) return fail(entry, error);
				if (ToLower(sourceHash) != ToLower(entry.ContentSha256)) {
					return fail(entry, "the contents of " + entry.Path + " changed since the lock was written. Install it again with "
						"Install from disk to accept the new contents, or put the locked version back there.");
				}
				if (!CopyTree(source, stage, error)) return fail(entry, "copying " + entry.Path + " failed: " + error);
				// A copy taken while the folder changed must not pass as the locked contents.
				std::string stagedHash;
				if (!PackageLockSources::ComputeContentSha256(stage, stagedHash, &error) || stagedHash != sourceHash) {
					return fail(entry, "the copy of " + entry.Path + " does not match the locked contents.");
				}
			}
			if (!VerifyManifest(stage, entry, error)) return fail(entry, "the restored folder cannot be used: " + error + ".");
			staged.push_back(stage);
		}

		// Everything verified: move into place, or put back what already moved.
		std::error_code ec;
		std::filesystem::create_directories(packagesDir, ec);
		for (size_t i = 0; i < staged.size(); ++i) {
			const std::filesystem::path target = packagesDir / Path::FromUtf8(entries[i].Name);
			std::string error;
			if (!MoveTree(staged[i], target, error)) {
				for (const std::filesystem::path& installed : result.InstalledFolders) std::filesystem::remove_all(installed, ec);
				return fail(entries[i], "moving it into " + Path::ToUtf8(packagesDir) + " failed: " + error);
			}
			result.InstalledFolders.push_back(target);
		}

		for (const PackageLockEntry& entry : entries) {
			PackageLockEntry hint = entry;
			hint.Url = PackageLockSources::StripCredentials(hint.Url);
			result.LockHints.push_back(std::move(hint));
		}
		result.Success = true;
		return result;
	}

}
