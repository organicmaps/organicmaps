#include "generator.hpp"

#include <QtGui/QGuiApplication>

#include <gflags/gflags.h>

#include <exception>
#include <iostream>

DEFINE_string(stylesDir, "data/styles/default", "Directory containing the light and dark symbol sources");
DEFINE_string(outputDir, "data/symbols", "Directory for the generated symbol atlases");

int main(int argc, char * argv[])
{
  try
  {
    gflags::ParseCommandLineFlags(&argc, &argv, true);
    QGuiApplication app(argc, argv);
    for (auto const * theme : {"light", "dark"})
      tools::BuildSkins(QString::fromStdString(FLAGS_stylesDir), QString::fromStdString(FLAGS_outputDir), theme);
    return 0;
  }
  catch (std::exception const & e)
  {
    std::cerr << e.what() << std::endl;
    return 1;
  }
}
