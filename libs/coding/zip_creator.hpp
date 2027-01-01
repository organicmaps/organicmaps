#pragma once

#include <string>
#include <vector>

enum class CompressionLevel
{
  NoCompression = 0,
  BestSpeed,
  BestCompression,
  DefaultCompression,
  Count
};

bool CreateZipFromFiles(std::vector<std::string> const & files, std::vector<std::string> const & filesInArchive,
                        std::string const & zipFilePath,
                        CompressionLevel compression = CompressionLevel::DefaultCompression);

bool CreateZipFromFiles(std::vector<std::string> const & files, std::string const & zipFilePath,
                        CompressionLevel compression = CompressionLevel::DefaultCompression);
