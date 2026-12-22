"""Checks the files that `ppo_train export` writes, and shows how to use them from Python.

    python check_export.py policy.json                  checks policy.json and the policy.onnx next to it
    python check_export.py policy.json --save-pt p.pt   also saves the policy as a PyTorch file

The JSON file holds worked examples: states with the outputs the C++ policy computed for them.
The policy is rebuilt from the files three ways and compared with them:

  numpy        the network from the JSON's parameters (float64): should match to ~1e-15
  onnxruntime  the ONNX model (float32): should match to ~1e-6       (if onnxruntime is installed)
  pytorch      an ActorCritic module with the skeleton's interface   (if torch is installed)
               and CleanRL's layer names, loaded with load_state_dict(): should match to ~1e-15

For a policy trained with the LQR handover, the LQR controller in the JSON is checked too.
Only numpy is required.
"""
import argparse
import json
import math
import os
import sys

import numpy as np


# ---- The policy from the JSON, with NumPy ---------------------------------------------------------
class RunningNorm:
    """The observation normaliser (the skeleton's normalize.py), from the JSON's "normalizer"."""

    def __init__(self, state):
        self.load_state_dict(state)

    def load_state_dict(self, state):
        self.mean = np.asarray(state["mean"], dtype=np.float64)
        self.var = np.asarray(state["var"], dtype=np.float64)
        self.epsilon = float(state["epsilon"])
        self.clip = float(state["clip"])

    def normalize(self, obs):
        return np.clip((obs - self.mean) / np.sqrt(self.var + self.epsilon), -self.clip, self.clip)


class NumpyPolicy:
    """The exported policy in plain NumPy: observation(s) in, (action, value) out."""

    def __init__(self, model):
        p = {k: np.asarray(v, dtype=np.float64) for k, v in model["parameters"].items()}
        self.norm = RunningNorm(model["normalizer"])
        self.actor = self._layers(p, "actor_mean")
        self.critic = self._layers(p, "critic")
        self.log_std = p["actor_logstd"]

    @staticmethod
    def _layers(p, prefix):
        layers, i = [], 0
        while f"{prefix}.{i}.weight" in p:
            layers.append((p[f"{prefix}.{i}.weight"], p[f"{prefix}.{i}.bias"]))
            i += 2  # nn.Sequential(Linear, Tanh, Linear, Tanh, Linear)
        return layers

    @staticmethod
    def _mlp(layers, x):
        for k, (w, b) in enumerate(layers):
            x = x @ w.T + b
            if k + 1 < len(layers):
                x = np.tanh(x)
        return x

    def action_mean(self, obs):
        return self._mlp(self.actor, self.norm.normalize(obs))

    def __call__(self, obs):
        """The action the trained policy runs (in [-1, 1], one per motor) and the critic's value."""
        x = self.norm.normalize(np.asarray(obs, dtype=np.float64))
        return np.clip(self._mlp(self.actor, x), -1.0, 1.0), self._mlp(self.critic, x)[..., 0]


def observe(th1, th2, w1, w2):
    """The observation of a state: angles from hanging straight down (rad), angular velocities (rad/s)."""
    return np.array([math.cos(th1), math.sin(th1), math.cos(th2), math.sin(th2), w1, w2])


def lqr_action(lqr, state):
    """The LQR controller of a handover policy: its cost V and its action, for a state (th1, th2, w1, w2)."""
    th1, th2, w1, w2 = state
    x = np.array([math.remainder(th1 - math.pi, 2 * math.pi), math.remainder(th2 - math.pi, 2 * math.pi), w1, w2])
    K, P = np.asarray(lqr["K"]), np.asarray(lqr["P"])
    return float(x @ P @ x), np.clip(-K @ x, -1.0, 1.0)


# ---- The policy as a PyTorch module: the skeleton's networks.py, with CleanRL's layer names ---------
def torch_actor_critic(model):
    import torch
    from torch import nn
    from torch.distributions import Normal

    class ActorCritic(nn.Module):
        def __init__(self, obs_dim, act_dim, hidden):
            super().__init__()

            def mlp(out_dim):
                layers, d = [], obs_dim
                for h in hidden:
                    layers += [nn.Linear(d, h), nn.Tanh()]
                    d = h
                return nn.Sequential(*layers, nn.Linear(d, out_dim))

            self.actor_mean = mlp(act_dim)
            self.actor_logstd = nn.Parameter(torch.zeros(1, act_dim))
            self.critic = mlp(1)

        def get_value(self, obs):
            return self.critic(obs).squeeze(-1)

        def get_action_and_value(self, obs, action=None):
            mean = self.actor_mean(obs)
            dist = Normal(mean, self.actor_logstd.exp().expand_as(mean))
            if action is None:
                action = dist.sample()
            return action, dist.log_prob(action).sum(-1), dist.entropy().sum(-1), self.get_value(obs)

    hidden = [int(h) for h in model["network"]["hidden"]]
    agent = ActorCritic(model["observation"]["size"], model["action"]["size"], hidden).double()
    agent.load_state_dict({k: torch.tensor(v, dtype=torch.float64) for k, v in model["parameters"].items()}, strict=True)
    return agent


# ---- The checks ------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description="Check the files written by ppo_train export.")
    ap.add_argument("json_file")
    ap.add_argument("--onnx", help="the ONNX file (default: next to the JSON file)")
    ap.add_argument("--save-pt", help="also save the policy as a PyTorch file (state_dict, normaliser, configuration)")
    args = ap.parse_args()

    with open(args.json_file, encoding="utf-8") as f:
        model = json.load(f)
    if model.get("format_version") != 1:
        sys.exit("not a policy exported by ppo_train (format_version 1)")
    examples = model["examples"]
    obs = np.array([e["observation"] for e in examples])
    want_action = np.array([e["action"] for e in examples])
    want_mean = np.array([e["action_mean"] for e in examples])
    want_value = np.array([e["value"] for e in examples])
    motors = " and ".join(model["action"]["motors"])
    print(f"{args.json_file}: {model['source']}, motors: {motors}, {len(examples)} worked examples")

    failed = []

    def report(name, errors, tolerance):
        worst = max(errors)
        ok = worst <= tolerance
        print(f"  {'ok  ' if ok else 'FAIL'} {name:<12} largest difference from the C++ outputs {worst:.1e} (allowed {tolerance:.0e})")
        if not ok:
            failed.append(name)

    # NumPy, float64
    policy = NumpyPolicy(model)
    action, value = policy(obs)
    report("numpy", [abs(action - want_action).max(), abs(policy.action_mean(obs) - want_mean).max(),
                     abs(value - want_value).max()], 1e-9)

    # The LQR of a handover policy
    lqr = model.get("lqr")
    if lqr and lqr.get("designed"):
        errors = []
        for e in examples:
            cost, u = lqr_action(lqr, e["state"])
            errors += [abs(cost - e["lqr_cost"]) / max(1.0, abs(e["lqr_cost"])), abs(u - np.array(e["lqr_action"])).max()]
        report("lqr", errors, 1e-9)

    # ONNX, float32
    onnx_file = args.onnx or os.path.splitext(args.json_file)[0] + ".onnx"
    try:
        import onnxruntime as ort
    except ImportError:
        print("  skip onnxruntime  (not installed: pip install onnxruntime)")
    else:
        if not os.path.exists(onnx_file):
            print(f"  FAIL onnxruntime  {onnx_file} not found")
            failed.append("onnxruntime")
        else:
            try:
                import onnx
                onnx.checker.check_model(onnx.load(onnx_file), full_check=True)
            except ImportError:
                pass
            session = ort.InferenceSession(onnx_file, providers=["CPUExecutionProvider"])
            a, v, m = session.run(["action", "value", "action_mean"], {"observation": obs.astype(np.float32)})
            report("onnxruntime", [abs(a - want_action).max(), abs(m - want_mean).max(), abs(v[:, 0] - want_value).max()], 1e-4)

    # PyTorch, float64, with the skeleton's ActorCritic interface
    try:
        import torch
    except ImportError:
        print("  skip pytorch      (not installed)")
        torch = None
    if torch is not None:
        agent = torch_actor_critic(model)
        x = torch.tensor(RunningNorm(model["normalizer"]).normalize(obs))
        with torch.no_grad():
            mean = agent.actor_mean(x).numpy()
            _, _, _, v = agent.get_action_and_value(x, torch.tensor(want_mean))
        report("pytorch", [abs(np.clip(mean, -1, 1) - want_action).max(), abs(mean - want_mean).max(),
                           abs(v.numpy() - want_value).max()], 1e-9)
        if args.save_pt:
            torch.save({"actor_critic": agent.state_dict(), "obs_norm": model["normalizer"], "action": model["action"],
                        "lqr": model.get("lqr"), "config": model["config"]}, args.save_pt)
            print(f"  saved {args.save_pt}: torch.load() it; 'actor_critic' loads into the ActorCritic above")
    elif args.save_pt:
        print("  cannot save a PyTorch file without torch")
        failed.append("save-pt")

    print("All checks passed." if not failed else "FAILED: " + ", ".join(failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
