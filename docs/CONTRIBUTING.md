# Contributing to DirtRoam

DirtRoam is an off-road navigation app for iPhone with CarPlay support in development.
Use the [DirtRoam repository](https://github.com/SeaWar741/DirtRoam) for changes to this fork.

## How Can I Contribute?

- [Report a bug or suggest a feature](#bug-reports-and-feature-requests)
- [Improve translations](#translations)
- [Design map styles, icons or interfaces](#uiux-map-styling-and-icons)
- [Contribute code](#code-contributions)
- [Test and review changes](#day-to-day-activities)
- [Submit your work](#submitting-your-changes)
- [Review the inherited contribution terms](#legal-requirements)

See [Communication](COMMUNICATION.md) for where to ask questions.

### Bug Reports and Feature Requests

Search [DirtRoam issues](https://github.com/SeaWar741/DirtRoam/issues) first.
If the issue is new, [open a report](https://github.com/SeaWar741/DirtRoam/issues/new/choose).

For bugs, include the app build or commit, iOS version, device or simulator,
steps to reproduce and expected result. For a map issue, mention the selected
layers and whether the region was downloaded. For CarPlay, specify which display
showed the problem. Remove personal information and private locations from logs,
screenshots and GPX files before sharing them.

For feature requests, describe what you were trying to do on the trail and
which screen or step could work better.

### Translations

Include the language, screen and suggested wording. The [translation guide](TRANSLATIONS.md)
covers the shared localization tools. Submit DirtRoam wording changes in this repository.

### UI/UX, map styling and icons

Share a mockup or a before-and-after screenshot on the relevant issue. Show
how the change works in light and dark mode where applicable. For icons, include
their source and license. See the [map styling instructions](STYLES.md) for the
shared renderer.

### Code Contributions

Start with the [build instructions](INSTALL.md) and the [directory structure](STRUCTURE.md).
For a change that affects several screens or the shared map engine, describe the
approach in an issue so others can check the trade-offs before implementation.

Use [git rebase](https://git-scm.com/book/en/v2/Git-Branching-Rebasing) to update
your own PR branch and keep the changes easy to review.

- [Pull request guide](PR_GUIDE.md)
- [How to write a commit message](COMMIT_MESSAGES.md)
- [Code style guide](CODE_STYLE_GUIDE.md)
- [More documentation](./)

### Day-to-day Activities

- Reproduce a bug and add the build, test steps and results to the existing issue.
- Link related reports and check whether an existing fix covers the same case.
- Test routes with and without waypoints, elevation data or downloaded maps.
- [Review code](PR_GUIDE.md#doing-good-code-review) and suggest regression tests.

## Submitting your changes

Open a [pull request](https://github.com/SeaWar741/DirtRoam/pulls) against
`SeaWar741/DirtRoam`. Include the issue, a summary of the change, test results
and any parts you could not verify. GitHub documents how to
[create a pull request from a fork](https://docs.github.com/en/pull-requests/collaborating-with-pull-requests/proposing-changes-to-your-work-with-pull-requests/creating-a-pull-request-from-a-fork).

### Legal Requirements

The following terms and sign-off instructions are reproduced from the
[Organic Maps contribution guide](https://github.com/organicmaps/organicmaps/blob/master/docs/CONTRIBUTING.md).

When contributing to this project, you must agree that you have authored 100%
of the content, that you have the necessary rights to the content and that
the content you contribute may be provided under the project license.

To contribute you must assure that you have read and are following the rules
stated in the [Developers Certificate of Origin](DCO.md) (DCO). We have
borrowed this procedure from the Linux kernel project to improve tracking of
who did what, and for legal reasons.

To sign-off a patch, just add a line in the commit message saying:

    Signed-off-by: Your Name <your@email.address>

Git has `-s` flag that can sign a commit for you. An example using it is:

    git commit -s -m 'An example commit message'

Use your real name or on some rare cases a company email address, but we
disallow pseudonyms or anonymous contributions.

### Code of Conduct

See the [community code of conduct](CODE_OF_CONDUCT.md) for guidance on participating in discussions.
