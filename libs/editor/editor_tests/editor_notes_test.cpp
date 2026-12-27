#include "testing/testing.hpp"

#include "editor/editor_notes.hpp"
#include "editor/server_api.hpp"

#include "geometry/mercator.hpp"

#include "platform/platform_tests_support/scoped_file.hpp"

using namespace editor;
using platform::tests_support::ScopedFile;

UNIT_TEST(Notes_Smoke)
{
  ScopedFile sf("test_notes.xml", ScopedFile::Mode::DoNotCreate);

  std::vector<Note> const expected{{mercator::ToLatLon({1, 2}), "Some note1"},
                                   {mercator::ToLatLon({2, 2}), "Some note2"},
                                   {mercator::ToLatLon({1, 1}), "Some note3"}};

  {
    Notes notes(sf.GetFullPath());
    for (auto const & e : expected)
      notes.CreateNote(e.m_point, e.m_note);
  }

  {
    Notes notes(sf.GetFullPath());
    auto const result = notes.GetNotesForTests();
    TEST_EQUAL(result.size(), 3, ());

    TEST(std::equal(result.begin(), result.end(), expected.begin(), [](Note const & lhs, Note const & rhs)
    { return lhs.m_point.EqualDxDy(rhs.m_point, Notes::kTolerance); }),
         ());
  }
}

UNIT_TEST(Notes_RejectedNoteDoesNotBlockLaterReports)
{
  ScopedFile file("rejected_notes.xml", ScopedFile::Mode::DoNotCreate);
  Notes notes(file.GetFullPath());
  notes.CreateNote({1, 2}, "Long report");
  notes.CreateNote({3, 4}, "Road closed");
  bool const uploaded = notes.Upload([](Note const & note)
  {
    if (note.m_note == "Long report")
      MYTHROW(osm::ServerApi06::NoteRejected, ("URI too long"));
    return 42;
  });
  TEST(uploaded, ());

  Notes const saved(file.GetFullPath());
  TEST_EQUAL(saved.UploadedNotesCount(), 1, ());
  TEST_EQUAL(saved.NotUploadedNotesCount(), 1, ());
  TEST_EQUAL(saved.GetNotesForTests().front().m_note, "Long report", ());
}

UNIT_TEST(Notes_UploadInterruptedWhileAddingNote)
{
  ScopedFile file("interrupted_notes.xml", ScopedFile::Mode::DoNotCreate);
  Notes notes(file.GetFullPath());
  notes.CreateNote({1, 2}, "Road closed");
  notes.CreateNote({3, 4}, "Missing bridge");
  auto const post = [&](Note const & note)
  {
    if (note.m_note == "Missing bridge")
      MYTHROW(osm::ServerApi06::ErrorAddingNote, ("HTTP 503"));
    notes.CreateNote({5, 6}, "New report");
    return 42;
  };
  TEST_THROW(notes.Upload(post), osm::ServerApi06::ErrorAddingNote, ());

  Notes const saved(file.GetFullPath());
  TEST_EQUAL(saved.UploadedNotesCount(), 1, ());
  TEST_EQUAL(saved.NotUploadedNotesCount(), 2, ());
  TEST_EQUAL(saved.GetNotesForTests().front().m_note, "Missing bridge", ());
  TEST_EQUAL(saved.GetNotesForTests().back().m_note, "New report", ());
}
