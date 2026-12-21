// VideoPlayers decoder for iOS and visionOS: AVAssetReader turns the file into BGRA frames and float PCM, which the
// engine's player queues, uploads and mixes exactly like Media Foundation (Windows) and MediaCodec (Android) output.
// One reader per track, so a full frame queue never starves the sound (the playback clock) and the other way round.
// AVAssetReader cannot seek: a seek starts new readers at the target time.

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include "Core/Log.hpp"
#include "Video/VideoDecoder.hpp"

#include <algorithm>
#include <cstring>

namespace Funke {

	namespace {
		struct Track {
			AVAssetTrack* Source = nil;
			AVAssetReader* Reader = nil;
			AVAssetReaderTrackOutput* Output = nil;
			NSDictionary* Settings = nil;
			bool Done = false;

			bool Start(AVAsset* asset, double seconds) {
				Stop();
				Done = false;
				NSError* error = nil;
				Reader = [[AVAssetReader alloc] initWithAsset:asset error:&error];
				if (!Reader) {
					FNK_CORE_WARN_TAG("Video", "AVAssetReader failed: {}", error ? error.localizedDescription.UTF8String : "?");
					return false;
				}
				Output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:Source outputSettings:Settings];
				Output.alwaysCopiesSampleData = NO;
				if (![Reader canAddOutput:Output]) {
					FNK_CORE_WARN_TAG("Video", "AVAssetReader cannot decode this track.");
					Stop();
					return false;
				}
				[Reader addOutput:Output];
				if (seconds > 0.0) {
					Reader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(seconds, 90000), kCMTimePositiveInfinity);
				}
				if (![Reader startReading]) {
					FNK_CORE_WARN_TAG("Video", "AVAssetReader did not start: {}",
						Reader.error ? Reader.error.localizedDescription.UTF8String : "?");
					Stop();
					return false;
				}
				return true;
			}

			void Stop() {
				if (Reader && Reader.status == AVAssetReaderStatusReading) {
					[Reader cancelReading];
				}
				Reader = nil;
				Output = nil;
			}

			// The next sample buffer (caller releases it); null with result End/Error/Again otherwise.
			CMSampleBufferRef Next(VideoDecoder::Result& result) {
				if (Done || !Output) {
					result = VideoDecoder::Result::End;
					return nullptr;
				}
				CMSampleBufferRef sample = [Output copyNextSampleBuffer];
				if (sample) {
					result = VideoDecoder::Result::Ok;
					return sample;
				}
				switch (Reader.status) {
				case AVAssetReaderStatusCompleted:
					Done = true;
					result = VideoDecoder::Result::End;
					break;
				case AVAssetReaderStatusFailed:
					FNK_CORE_WARN_TAG("Video", "Decoding failed: {}", Reader.error ? Reader.error.localizedDescription.UTF8String : "?");
					Done = true;
					result = VideoDecoder::Result::Error;
					break;
				default:
					result = VideoDecoder::Result::Again;
					break;
				}
				return nullptr;
			}
		};

		NSData* ChannelLayout(int channels) {
			AudioChannelLayout layout{};
			layout.mChannelLayoutTag = channels == 1 ? kAudioChannelLayoutTag_Mono : kAudioChannelLayoutTag_Stereo;
			return [NSData dataWithBytes:&layout length:sizeof(layout)];
		}

		class AppleVideoDecoder final : public VideoDecoder {
		public:
			~AppleVideoDecoder() override {
				@autoreleasepool {
					m_Video.Stop();
					m_Audio.Stop();
				}
			}

			bool Open(const std::string& utf8Path, bool wantVideo, VideoStreamInfo& info, std::string& error) override {
				@autoreleasepool {
					NSString* path = [[NSString alloc] initWithBytes:utf8Path.data() length:utf8Path.size() encoding:NSUTF8StringEncoding];
					if (!path || ![NSFileManager.defaultManager isReadableFileAtPath:path]) {
						error = "cannot open file";
						return false;
					}
					m_Asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:path]
						options:@{ AVURLAssetPreferPreciseDurationAndTimingKey: @YES }];
					// Local files: the synchronous accessors only read the header. Open runs once on the main thread.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
					NSArray<AVAssetTrack*>* videoTracks = [m_Asset tracksWithMediaType:AVMediaTypeVideo];
					NSArray<AVAssetTrack*>* audioTracks = [m_Asset tracksWithMediaType:AVMediaTypeAudio];
					const CMTime duration = m_Asset.duration;
#pragma clang diagnostic pop
					if (CMTIME_IS_NUMERIC(duration)) {
						info.Duration = std::max(0.0, CMTimeGetSeconds(duration));
					}

					if (wantVideo && videoTracks.count > 0 && OpenVideo(videoTracks.firstObject)) {
						info.HasVideo = true;
						info.Width = m_Width;
						info.Height = m_Height;
					}
					if (audioTracks.count > 0 && OpenAudio(audioTracks.firstObject)) {
						info.HasAudio = true;
						info.SampleRate = m_SampleRate;
						info.Channels = m_Channels;
					}
					if (!info.HasVideo && !info.HasAudio) {
						error = videoTracks.count + audioTracks.count == 0 ? "unsupported container" : "no decodable track";
						return false;
					}
					return true;
				}
			}

			Result ReadVideo(DecodedVideoFrame& frame) override {
				@autoreleasepool {
					Result result = Result::End;
					CMSampleBufferRef sample = m_Video.Next(result);
					if (!sample) {
						return result;
					}
					CVImageBufferRef image = CMSampleBufferGetImageBuffer(sample);
					if (!image) {
						// Marker buffers (end of a time range, dropped frames) carry no picture.
						CFRelease(sample);
						return Result::Again;
					}
					frame.Time = CMTimeGetSeconds(CMSampleBufferGetOutputPresentationTimeStamp(sample));
					frame.Rgba.resize(static_cast<size_t>(m_Width) * m_Height * 4);
					CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
					const uint8_t* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(image));
					const size_t stride = CVPixelBufferGetBytesPerRow(image);
					const int width = std::min(m_Width, static_cast<int>(CVPixelBufferGetWidth(image)));
					const int height = std::min(m_Height, static_cast<int>(CVPixelBufferGetHeight(image)));
					if (base) {
						for (int y = 0; y < height; ++y) {
							const uint8_t* src = base + static_cast<size_t>(y) * stride;
							uint8_t* dst = frame.Rgba.data() + static_cast<size_t>(y) * m_Width * 4;
							for (int x = 0; x < width; ++x) {
								dst[0] = src[2];
								dst[1] = src[1];
								dst[2] = src[0];
								dst[3] = 255;
								src += 4;
								dst += 4;
							}
						}
					}
					CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
					CFRelease(sample);
					return base ? Result::Ok : Result::Again;
				}
			}

			Result ReadAudio(std::vector<float>& samples, double& time) override {
				@autoreleasepool {
					Result result = Result::End;
					CMSampleBufferRef sample = m_Audio.Next(result);
					if (!sample) {
						return result;
					}
					CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
					const size_t bytes = block ? CMBlockBufferGetDataLength(block) : 0;
					if (bytes < sizeof(float)) {
						CFRelease(sample);
						return Result::Again;
					}
					samples.resize(bytes / sizeof(float));
					const OSStatus status = CMBlockBufferCopyDataBytes(block, 0, samples.size() * sizeof(float), samples.data());
					time = CMTimeGetSeconds(CMSampleBufferGetOutputPresentationTimeStamp(sample));
					CFRelease(sample);
					return status == kCMBlockBufferNoErr ? Result::Ok : Result::Again;
				}
			}

			bool Seek(double seconds) override {
				@autoreleasepool {
					seconds = std::max(0.0, seconds);
					bool ok = true;
					if (m_Video.Source) ok = m_Video.Start(m_Asset, seconds) && ok;
					if (m_Audio.Source) ok = m_Audio.Start(m_Asset, seconds) && ok;
					return ok;
				}
			}

		private:
			bool OpenVideo(AVAssetTrack* track) {
				const CGSize size = track.naturalSize;
				m_Width = static_cast<int>(size.width);
				m_Height = static_cast<int>(size.height);
				if (m_Width <= 0 || m_Height <= 0) {
					return false;
				}
				m_Video.Source = track;
				m_Video.Settings = @{
					(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
					(id)kCVPixelBufferWidthKey: @(m_Width),
					(id)kCVPixelBufferHeightKey: @(m_Height),
				};
				if (!m_Video.Start(m_Asset, 0.0)) {
					m_Video = {};
					return false;
				}
				return true;
			}

			bool OpenAudio(AVAssetTrack* track) {
				double rate = 0.0;
				int channels = 0;
				for (id description in track.formatDescriptions) {
					const AudioStreamBasicDescription* asbd =
						CMAudioFormatDescriptionGetStreamBasicDescription((__bridge CMAudioFormatDescriptionRef)description);
					if (asbd) {
						rate = asbd->mSampleRate;
						channels = static_cast<int>(asbd->mChannelsPerFrame);
						break;
					}
				}
				// The reader converts to exactly what Open reports: the file's rate, mono or stereo (more is downmixed).
				m_SampleRate = rate > 0.0 ? static_cast<int>(rate) : 44100;
				m_Channels = channels == 1 ? 1 : 2;
				m_Audio.Source = track;
				m_Audio.Settings = @{
					AVFormatIDKey: @(kAudioFormatLinearPCM),
					AVLinearPCMBitDepthKey: @32,
					AVLinearPCMIsFloatKey: @YES,
					AVLinearPCMIsBigEndianKey: @NO,
					AVLinearPCMIsNonInterleaved: @NO,
					AVSampleRateKey: @(m_SampleRate),
					AVNumberOfChannelsKey: @(m_Channels),
					AVChannelLayoutKey: ChannelLayout(m_Channels),
				};
				if (!m_Audio.Start(m_Asset, 0.0)) {
					m_Audio = {};
					return false;
				}
				return true;
			}

			AVURLAsset* m_Asset = nil;
			Track m_Video;
			Track m_Audio;
			int m_Width = 0;
			int m_Height = 0;
			int m_SampleRate = 0;
			int m_Channels = 0;
		};
	}

	std::unique_ptr<VideoDecoder> CreateAppleVideoDecoder() {
		return std::make_unique<AppleVideoDecoder>();
	}

}
