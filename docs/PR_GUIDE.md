# Pull Request Guide

Submit DirtRoam changes to [SeaWar741/DirtRoam](https://github.com/SeaWar741/DirtRoam/pulls).
These recommendations adapt the [upstream review guide](https://github.com/organicmaps/organicmaps/blob/master/docs/PR_GUIDE.md)
for contributors to this fork.

## Writing a good Pull Request (PR)

- Keep each PR focused on one feature, fix or refactoring. Split unrelated changes into separate PRs.
- Use a short English title with a [subsystem prefix](COMMIT_MESSAGES.md), such as `[ios]`, `[carplay]` or `[routing]`.
- Describe the problem, what changed and how you tested it. Link related issues and use `Fixes #123` when the change resolves an issue.
- For UI changes, include screenshots or a short recording. Remove private locations, names and device identifiers before posting.
- If you used an LLM for code, tests, documentation or translations, describe its role and include the model name and effort level if applicable. Review and verify everything you submit.
- Follow the [code style guide](CODE_STYLE_GUIDE.md). Explain complex algorithms and link the source or derivation.
- Keep individual commits buildable. Include tests with the behavior they cover, and keep generated files such as strings or styles in a separate commit.
- Rebase your branch when necessary. Keep review fixes separate during review and fold them into related commits when preparing the final history.
- Mark unfinished work as a draft.

### Testing

List the build, device or simulator and iOS version. Name the checks you ran and any
you could not run. For changes affecting maps or navigation, consider the relevant cases.

- On iPhone, check portrait and landscape, light and dark mode, and the return to the map after closing a screen.
- On CarPlay, distinguish simulator checks from tests on a connected display.
- For GPX imports, try a track with waypoints and one without elevation data.
- For shared code, run the relevant unit or integration tests and note which targets you verified.

## Doing good code review

- Explain how an issue affects the change and suggest a concrete improvement. Call out good design choices too.
- Ask for clearer code or comments when future readers would need an explanation.
- Check the PR description, test results and commit history. Indicate which parts you reviewed.
- Address each comment with a fix or a reasoned reply before resolving the conversation.
- Ask for another opinion if a disagreement remains. Request a fresh review after substantial changes.
- Approve the work you have reviewed when you are satisfied with it. Leave the merge to someone with access to the repository.

## Recommendations

Clarify the task before starting a large change. Discuss substantial refactoring
in an [issue](https://github.com/SeaWar741/DirtRoam/issues) and split it into
reviewable steps. Keep functions and files focused on a clear responsibility.
