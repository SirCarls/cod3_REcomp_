"""A yes/no question that a running job puts to the player."""
from __future__ import annotations

import threading
from typing import Callable, List


class QuestionFromJob:
    """The window belongs to one thread and the job runs in another: the question is handed over, and the job waits for
    the answer. A job that is stopped meanwhile takes it for a no."""
    CANCEL_IS_ASKED_EVERY = 0.2                 # seconds

    def __init__(self, in_window: Callable[[Callable[[], None]], None], ask: Callable[[str], bool],
                 cancel: threading.Event) -> None:
        """in_window: has the window's thread do something. ask: shows a question there and gives the answer."""
        self._in_window = in_window
        self._ask = ask
        self._cancel = cancel

    def ask(self, question: str) -> bool:
        answers: List[bool] = []
        answered = threading.Event()

        def show() -> None:
            try:
                answers.append(self._ask(question))
            finally:
                answered.set()                  # also when the window couldn't be shown: the job must not wait forever
        self._in_window(show)
        while not answered.wait(self.CANCEL_IS_ASKED_EVERY):
            if self._cancel.is_set():
                return False
        return bool(answers) and answers[0]
